#!/usr/bin/env python3
"""Use temporary accounts and a controlled Provider for real Qt/Backend session verification."""

import argparse
import asyncio
from contextlib import contextmanager, asynccontextmanager
import json
import os
from pathlib import Path
import secrets
import socket
import subprocess
import sys
import tempfile
import threading
from uuid import uuid4
import time
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from backend.agent_service.layout_plan import layout_plan_from_surface
from backend.demo_app import create_demo_app
from backend.workspace.auth import password_hasher
from backend.workspace.repository import WorkspaceRepository


class ControlledProvider:
    async def generate_layout_plan(self, prompt, current, catalog, **kwargs):
        if prompt == "慢响应":
            await asyncio.sleep(3)
        if prompt == "并发编排":
            await asyncio.sleep(1.2)
        if prompt == "拒绝请求":
            return {"decision": "reject", "intentKind": "non_layout", "capabilities": [],
                    "version": "0.1", "root": {}}
        plan = layout_plan_from_surface(current, catalog)
        if plan["root"]["kind"] == "layout":
            plan["root"]["type"] = "Row" if plan["root"]["type"] == "Column" else "Column"
        ambiguous = prompt in {"近似布局", "备用布局"}
        if prompt == "备用布局":
            plan["root"] = {"kind": "layout", "type": "Grid", "children": []}
        return dict(plan, decision="allow", intentKind="ambiguous_layout" if ambiguous else "layout",
                    capabilities=["layout.row-column"])


def serve(port, directory, faults, ttl):
    import uvicorn
    from fastapi import Request
    from fastapi.responses import JSONResponse

    app = create_demo_app(database_path=directory / "calculation.sqlite3",
                          workspace_database_path=directory / "workspace.sqlite3",
                          llm_adapter=ControlledProvider(), workspace_token_ttl=ttl)
    create_lost = faults
    save_lost = faults
    first_session = None
    requests = {}
    peak_threads = 0
    login_milliseconds = []

    @app.middleware("http")
    async def lost_response(request: Request, call_next):
        nonlocal create_lost, save_lost, first_session, peak_threads
        path = request.url.path
        started = time.monotonic()
        if faults and request.method == "GET" and first_session and path == "/api/sessions/" + first_session:
            await asyncio.sleep(.3)
        if faults and request.method == "POST" and path == "/api/sessions" and first_session is None:
            first_session = (await request.json()).get("id")
        group = ("business" if path.startswith(("/api/calculations", "/api/monitoring"))
                 else "composition" if path == "/compose" else "personal" if path.startswith("/api/") else "other")
        requests[group] = requests.get(group, 0) + 1
        peak_threads = max(peak_threads, threading.active_count())
        save_loss_candidate = (request.method == "POST" and path.endswith("/turns") and save_lost
                               and (await request.json()).get("input") == "保存回包丢失")
        response = await call_next(request)
        if path == "/api/auth/login":
            login_milliseconds.append(round((time.monotonic() - started) * 1000, 2))
        if request.method == "POST" and response.status_code == 200:
            if path == "/api/sessions" and create_lost:
                create_lost = False
                return JSONResponse(status_code=503, content={"error": {"message": "模拟创建回包丢失"}})
            if save_loss_candidate:
                save_lost = False
                return JSONResponse(status_code=503, content={"error": {"message": "模拟保存回包丢失"}})
        return response

    previous = app.router.lifespan_context

    @asynccontextmanager
    async def lifespan(application):
        nonlocal peak_threads
        async with previous(application):
            async def sample():
                nonlocal peak_threads
                while True:
                    peak_threads = max(peak_threads, threading.active_count())
                    await asyncio.sleep(.05)

            sampler = asyncio.create_task(sample())
            try:
                yield
            finally:
                sampler.cancel()
                await asyncio.gather(sampler, return_exceptions=True)
                print("TEST_METRICS " + json.dumps({"requests": requests, "peakThreads": peak_threads,
                    "compositionInFlight": application.state.composition_in_flight,
                    "loginMilliseconds": login_milliseconds}), flush=True)

    app.router.lifespan_context = lifespan
    uvicorn.run(app, host="127.0.0.1", port=port)


@contextmanager
def backend(directory, output, name, faults=False, ttl=28800, capacity=None):
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
    with (output / (name + ".log")).open("w") as log:
        command = [sys.executable, __file__, "--serve", str(port), "--directory", str(directory), "--ttl", str(ttl)]
        if faults:
            command.append("--faults")
        environment = dict(os.environ)
        if capacity is not None:
            environment["A2UI_COMPOSITION_MAX_IN_FLIGHT"] = str(capacity)
        child = subprocess.Popen(command, cwd=ROOT, stdout=log, stderr=log, env=environment)
        try:
            base_url = "http://127.0.0.1:{}".format(port)
            for _ in range(100):
                try:
                    with urlopen(base_url + "/health", timeout=.2) as response:
                        assert json.load(response)["status"] == "ok"
                    break
                except OSError:
                    if child.poll() is not None:
                        raise RuntimeError("Backend startup failed")
                    time.sleep(.1)
            else:
                raise RuntimeError("Backend not ready")
            yield base_url
        finally:
            child.terminate()
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()


def qt_test(executable, runtime, output, base_url, password, test, scale):
    destination = output / ("scale-" + scale)
    destination.mkdir(exist_ok=True)
    environment = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_SCALE_FACTOR=scale,
                       QT_PLUGIN_PATH=str(runtime / "plugins"), LD_LIBRARY_PATH=str(runtime / "lib"),
                       A2UI_TEST_SOURCE_ROOT=str(ROOT),
                       A2UI_WORKSPACE_TEST_URL=base_url, A2UI_WORKSPACE_TEST_PASSWORD=password,
                       A2UI_WORKSPACE_TEST_SCREENSHOTS=str(destination))
    with (destination / (test + ".log")).open("w") as log:
        subprocess.run([str(executable), test], env=environment, cwd=ROOT, stdout=log,
                       stderr=subprocess.STDOUT, check=True, timeout=120)


def run(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="a2ui-personal-smoke-") as name:
        directory = Path(name)
        password = secrets.token_urlsafe(24)
        repository = WorkspaceRepository(directory / "workspace.sqlite3")
        start = time.monotonic()
        try:
            for username in ("alice", "bob"):
                repository.initialize_user(username, password_hasher.hash(password))
        finally:
            repository.close()
        print("两个临时账号初始化耗时 {:.3f}s".format(time.monotonic() - start), flush=True)
        with backend(directory, output, "backend-first", faults=True) as url:
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "jointLifecycle", "1.00")
        with backend(directory, output, "backend-restart") as url:
            for scale in ("1.00", "1.25", "1.50"):
                qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "restartRecovery", scale)
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "registrationFlow", "1.00")
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "loginDialogFailure", "1.00")
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "favoritesLifecycle", "1.00")
        with backend(directory, output, "backend-favorites") as url:
            for scale in ("1.00", "1.25", "1.50"):
                qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "favoritesRecovery", scale)
                qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "presentationScales", scale)
        with backend(directory, output, "backend-cancel", capacity=1) as url:
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "cancelComposition", "1.00")
        repository = WorkspaceRepository(directory / "workspace.sqlite3")
        try:
            bob = repository.user("bob")["id"]
            alice = repository.user("alice")["id"]
            corrupt_session = str(uuid4())
            repository.create_session(bob, corrupt_session)
            repository.append_turn(bob, corrupt_session, str(uuid4()), "历史测试", "ai", {}, lambda _: None)
            repository.create_favorite(alice, str(uuid4()), "失效收藏", {}, lambda _: None)
        finally:
            repository.close()
        with backend(directory, output, "backend-invalid") as url:
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "invalidHistory", "1.00")
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "invalidFavorite", "1.00")
        repository = WorkspaceRepository(directory / "workspace.sqlite3")
        try:
            alice = repository.user("alice")["id"]
            bob = repository.user("bob")["id"]
            sessions = repository.list_sessions(alice, "")
            counts = [len(repository.session_detail(alice, item["id"])["turns"]) for item in sessions]
            assert sorted(counts) == [1, 5], counts
            assert not repository.list_sessions(bob, "")
            registered = repository.user("registered-test")
            assert password_hasher.verify(registered["password_hash"], password)
            registered_sessions = repository.list_sessions(registered["id"], "")
            assert len(registered_sessions) == 1
            assert len(repository.session_detail(registered["id"], registered_sessions[0]["id"])["turns"]) == 1
            favorite_names = sorted(item["name"] for item in repository.list_favorites(alice, ""))
            long_name = "长" * 60 + "长名称收藏测试"
            assert len(favorite_names) == 4, favorite_names
            assert "无会话起始布局" in favorite_names, favorite_names
            assert "我的双计算器" in favorite_names, favorite_names
            assert long_name in favorite_names, favorite_names
            assert any(name.startswith("收藏 ") for name in favorite_names), favorite_names
            assert "待删除收藏" not in favorite_names, favorite_names
            assert "失效收藏" not in favorite_names, favorite_names
            assert not repository.list_favorites(bob, "")
            (output / "result.json").write_text(json.dumps({"aliceTurnCounts": counts, "bobSessions": 0,
                "aliceFavorites": favorite_names, "bobFavorites": 0,
                "scales": ["1.00", "1.25", "1.50"], "realProviderCalls": 0,
                "selfRegistrationPassed": True}, indent=2) + "\n")
        finally:
            repository.close()


        stress = directory / "stress"
        repository = WorkspaceRepository(stress / "workspace.sqlite3")
        try:
            for username in ("alice", "bob"):
                repository.initialize_user(username, password_hasher.hash(password))
        finally:
            repository.close()
        with backend(stress, output, "backend-stress") as url:
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "concurrentWorkspaces", "1.00")
        repository = WorkspaceRepository(stress / "workspace.sqlite3")
        try:
            counts = []
            for username in ("alice", "bob"):
                owner = repository.user(username)["id"]
                counts.extend(len(repository.session_detail(owner, item["id"])["turns"])
                              for item in repository.list_sessions(owner, ""))
            assert len(counts) == 6 and sum(counts) == 8, counts
        finally:
            repository.close()
        expiry = directory / "expiry"
        repository = WorkspaceRepository(expiry / "workspace.sqlite3")
        try:
            repository.initialize_user("bob", password_hasher.hash(password))
        finally:
            repository.close()
        with backend(expiry, output, "backend-expiry", ttl=2) as url:
            qt_test(args.qt.resolve(), args.runtime.resolve(), output, url, password, "expiryWhileComposing", "1.00")
        repository = WorkspaceRepository(expiry / "workspace.sqlite3")
        try:
            owner = repository.user("bob")["id"]
            sessions = repository.list_sessions(owner, "")
            assert len(sessions) == 1 and not repository.session_detail(owner, sessions[0]["id"])["turns"]
        finally:
            repository.close()
        metrics = {}
        for log in sorted(output.glob("backend-*.log")):
            metric_lines = [line for line in log.read_text().splitlines() if line.startswith("TEST_METRICS ")]
            assert len(metric_lines) == 1, log
            metrics[log.stem] = json.loads(metric_lines[0][len("TEST_METRICS "):])
        assert metrics["backend-first"]["requests"]["composition"] == 6, metrics
        assert metrics["backend-stress"]["requests"]["composition"] == 12, metrics
        assert metrics["backend-favorites"]["requests"].get("composition", 0) == 0, metrics
        assert metrics["backend-cancel"]["requests"].get("composition") == 2, metrics
        assert all(metric["compositionInFlight"] == 0 for metric in metrics.values())
        result = json.loads((output / "result.json").read_text())
        result.update({"concurrentWorkspaces": 6, "concurrentTurns": sum(counts),
                       "expiredContextLateTurns": 0, "invalidHistoryRejected": True,
                       "favoriteCompositionCalls": 0, "cancelCompositionPassed": True,
                       "metrics": metrics})
        (output / "result.json").write_text(json.dumps(result, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qt", type=Path)
    parser.add_argument("--runtime", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--serve", type=int)
    parser.add_argument("--directory", type=Path)
    parser.add_argument("--faults", action="store_true")
    parser.add_argument("--ttl", type=int, default=28800)
    args = parser.parse_args()
    if args.serve:
        serve(args.serve, args.directory, args.faults, args.ttl)
    elif args.qt and args.runtime and args.output:
        run(args)
    else:
        parser.error("--qt, --runtime and --output are required")


if __name__ == "__main__":
    main()
