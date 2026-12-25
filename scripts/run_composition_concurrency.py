#!/usr/bin/env python3
"""Local-only HTTP concurrency evaluation against a real single-worker Uvicorn."""
import argparse
import concurrent.futures
import contextlib
import hashlib
import json
import os
from pathlib import Path
import platform
import socket
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.error import HTTPError
from urllib.request import Request, ProxyHandler, build_opener

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
LOAD_VERSION = "composition-http-v1"
TIMEOUT = 3
SCENARIOS = [
    ("single", 1, "normal"), ("low", 2, "normal"),
    ("reverse", 4, "reverse"), ("slow", 4, "slow"),
    ("burst", 8, "slow"), ("saturation", 48, "reverse"),
    ("faults", 4, "faults"), ("deadline", 2, "deadline"),
    ("blocked", 4, "blocked"),
]
OPENER = build_opener(ProxyHandler({}))


def write_json(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n")


def log_event(path, event):
    with path.open("a", encoding="utf-8") as stream:
        stream.write(json.dumps(event, ensure_ascii=False) + "\n")


def current_surface(identity):
    surface = json.loads((ROOT / "shared/layout-presets/calculation.json").read_text())
    for node in surface["nodes"]:
        if node["id"] == "calculator-main":
            node["id"] = identity
        if "children" in node:
            node["children"] = [identity if item == "calculator-main" else item
                                for item in node["children"]]
    return surface


def envelope(identity, layout):
    return {"decision": "allow", "intentKind": "layout", "version": "0.1",
            "capabilities": ["layout.row-column", "component.select"],
            "root": {"kind": "layout", "type": layout, "children": [
                {"kind": "existing", "type": "Calculator", "id": identity}]}}


def planned_request(round_id, scenario, mode, index):
    identity = f"calc-{round_id}-{scenario}-{index}"
    layout = "Row" if index % 2 == 0 else "Column"
    delay = {"normal": .1, "reverse": 1.4 - (index % 4) * .3,
             "slow": 2.2, "blocked": 1.4, "faults": .2, "deadline": .1}[mode]
    fault = (["reject", "malformed", "disconnect", "429"][index]
             if mode == "faults" else ["timeout", "drip"][index]
             if mode == "deadline" else "ok")
    # Same prompt for adjacent requests, distinct current Surface identities.
    prompt = f"{round_id}/{scenario}/{index // 2}"
    expected = {"reject": "unsupported_capability", "malformed": "intent_uncertain",
                "disconnect": "intent_uncertain", "429": "intent_uncertain",
                "timeout": "intent_uncertain", "drip": "ok"}[fault] if fault != "ok" else "ok"
    return {"id": identity, "prompt": prompt, "surface": current_surface(identity),
            "layout": layout, "delay": delay, "fault": fault, "expected": expected}


def provider(port, plan_path, event_path):
    entries = {item["id"]: item for item in json.loads(plan_path.read_text())}
    lock = threading.Lock()
    active = 0

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_POST(self):
            nonlocal active
            context = json.loads(json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                                 ["messages"][-1]["content"])
            identity = next(node["id"] for node in context["currentSurface"]["nodes"]
                            if node["type"] == "Calculator")
            entry = entries[identity]
            assert context["instruction"] == entry["prompt"]
            assert context["currentSurface"] == entry["surface"]
            with lock:
                active += 1
                log_event(event_path, {"id": identity, "event": "start", "at": time.monotonic(),
                                       "active": active})
            fault = entry["fault"]
            try:
                time.sleep(entry["delay"])
                if fault == "disconnect":
                    self.connection.shutdown(socket.SHUT_RDWR)
                    return
                if fault == "timeout":
                    time.sleep(TIMEOUT + 1)
                payload = envelope(identity, entry["layout"])
                if fault == "reject":
                    payload.update(decision="reject", intentKind="unsupported_capability",
                                   capabilities=["appearance.style"], root={})
                content = "broken JSON" if fault == "malformed" else json.dumps(payload)
                body = json.dumps({"model": "local-simulated",
                                   "choices": [{"message": {"content": content}}]}).encode()
                self.send_response(429 if fault == "429" else 200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                if fault == "drip":
                    for i in range(0, len(body), 64):
                        self.wfile.write(body[i:i+64])
                        self.wfile.flush()
                        time.sleep(.75)
                else:
                    self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError):
                pass
            finally:
                with lock:
                    active -= 1
                    log_event(event_path, {"id": identity, "event": "finish", "at": time.monotonic(),
                                           "active": active})

    class SimulationServer(ThreadingHTTPServer):
        request_queue_size = int(os.environ.get("A2UI_SIMULATION_BACKLOG", "5"))

    SimulationServer(("127.0.0.1", port), Handler).serve_forever()


def backend(port, lag_path):
    """Use the normal application with test-only blocking and event loop probes."""
    import asyncio
    import uvicorn
    from backend.demo_app import create_demo_app
    from backend.business.calculation.repository import CalculationRepository
    original = CalculationRepository.create

    def delayed_create(self, expression, result):
        if expression == "concurrency-blocked":
            time.sleep(1.0)
        return original(self, expression, result)

    CalculationRepository.create = delayed_create
    if os.environ.get("A2UI_SIMULATION_STAGE") == "S0":
        app = create_demo_app()
    else:
        def observe(payload, metrics, provider_record):
            log_event(lag_path.with_name("request-metrics.jsonl"), {
                "prompt": payload.prompt, "surface": payload.currentSurface,
                "metrics": metrics.snapshot(), "provider": vars(provider_record),
            })
        app = create_demo_app(composition_observer=observe)
    previous = app.router.lifespan_context

    async def probe():
        while True:
            before = time.monotonic()
            await asyncio.sleep(.05)
            log_event(lag_path, {"at": time.monotonic(),
                                 "lagMs": max(0, (time.monotonic() - before - .05) * 1000),
                                 "localInFlight": getattr(app.state, "composition_in_flight", None)})

    @contextlib.asynccontextmanager
    async def measured(application):
        async with previous(application):
            task = asyncio.create_task(probe())
            try:
                yield
            finally:
                task.cancel()
                with contextlib.suppress(asyncio.CancelledError):
                    await task

    app.router.lifespan_context = measured
    uvicorn.run(app, host="127.0.0.1", port=port, access_log=False)


def request(base, path, data=None, method=None):
    started = time.monotonic()
    try:
        req = Request(base + path, data=json.dumps(data).encode() if data is not None else None,
                      headers={"Content-Type": "application/json"}, method=method)
        try:
            response = OPENER.open(req, timeout=25)
        except HTTPError as error:
            response = error
        with response:
            status, body = response.status, json.loads(response.read())
    except Exception as error:
        status, body = 0, {"error": {"code": type(error).__name__}}
    return {"path": path, "method": method or ("POST" if data is not None else "GET"),
            "started": started, "finished": time.monotonic(), "status": status, "body": body,
            "seconds": time.monotonic() - started}


def compose(base, entry, stage):
    result = request(base, "/compose", {"prompt": entry["prompt"], "currentSurface": entry["surface"]})
    body = result["body"]
    actual = body.get("error", {}).get("code", "ok")
    expected = entry["expected"]
    if stage == "A0" and entry["fault"] == "drip":
        expected = "intent_uncertain"
    if actual == "ok":
        surface = body.get("surface", {})
        nodes = {node["id"]: node for node in surface.get("nodes", [])}
        correct = (result["status"] == 200 and expected == "ok"
                   and len(nodes) == 2 and nodes.get(entry["id"], {}).get("type") == "Calculator"
                   and nodes.get(surface.get("root"), {}).get("type") == entry["layout"]
                   and nodes.get(surface.get("root"), {}).get("children") == [entry["id"]])
    elif actual == "composition_overloaded":
        correct = stage == "A0" and result["status"] == 429 and "surface" not in body
    else:
        correct = actual == expected and result["status"] == 422 and "surface" not in body
    return dict(result, id=entry["id"], expected=expected, actual=actual, correct=correct)


def business(base, identity, blocked=False):
    rows = []

    def record(path, data=None, method=None, check=lambda body: True, status=200):
        row = request(base, path, data, method)
        row["correct"] = row["status"] == status and check(row["body"])
        rows.append(row)
        return row["body"]

    surface = current_surface(identity)
    record("/health", check=lambda b: b.get("status") == "ok")
    snapshot = record("/api/monitoring/snapshot", check=lambda b: len(b.get("points", [])) == 3)
    if snapshot.get("alarms"):
        alarm = snapshot["alarms"][0]["id"]
        record(f"/api/monitoring/alarms/{alarm}/acknowledge", {},
               check=lambda b: any(a["id"] == alarm and a["acknowledged"] for a in b.get("alarms", [])))
    record("/surface/compile", {"currentSurface": surface,
           "plan": {"version": "0.1", "root": envelope(identity, "Row")["root"]}},
           check=lambda b: any(n["id"] == identity for n in b.get("surface", {}).get("nodes", [])))
    record("/surface/import", surface, check=lambda b: b.get("surface") == surface)
    record("/surface/export", surface, check=lambda b: b == surface)
    expr = "concurrency-blocked" if blocked else identity
    created = record("/api/calculations", {"expression": expr, "result": 42},
                     check=lambda b: b.get("expression") == expr and b.get("result") == 42, status=201)
    if created.get("id"):
        rid = created["id"]
        record(f"/api/calculations/{rid}", {"note": identity}, "PATCH",
               check=lambda b: b.get("id") == rid and b.get("note") == identity)
        record("/api/calculations", check=lambda b: any(r["id"] == rid and r["note"] == identity for r in b))
    record("/api/calculations/summary", check=lambda b: b.get("count", 0) > 0)
    return rows


def free_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def sample_resources(pid, stop, output):
    proc = Path(f"/proc/{pid}")
    while not stop.wait(.05):
        try:
            status = dict(line.split(":", 1) for line in (proc / "status").read_text().splitlines())
            stat = (proc / "stat").read_text().split()
            sockets = sum(os.readlink(fd).startswith("socket:") for fd in (proc / "fd").iterdir()
                          if fd.exists())
            log_event(output, {"at": time.monotonic(), "threads": int(status["Threads"]),
                              "rssKiB": int(status["VmRSS"].split()[0]), "sockets": sockets,
                              "cpuTicks": int(stat[13]) + int(stat[14])})
        except (OSError, KeyError):
            continue


def run(args):
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    warmup = planned_request(0, "warmup", "normal", 0)
    plan = [warmup]
    batches = []
    for round_id in range(1, args.rounds + 1):
        for scenario, count, mode in SCENARIOS:
            if args.scenario and scenario != args.scenario:
                continue
            entries = [planned_request(round_id, scenario, mode, index) for index in range(count)]
            recovery = planned_request(round_id, scenario + "-recovery", "normal", 0)
            plan.extend(entries + [recovery])
            batches.append((round_id, scenario, entries, recovery))
    if args.lifecycle_only:
        if args.stage != "A0" or args.capacity != 1:
            raise ValueError("lifecycle experiment requires A0 and capacity 1")
        dropped = planned_request(1, "client-disconnect", "deadline", 0)
        recovery = planned_request(1, "disconnect-recovery", "normal", 0)
        closing = planned_request(1, "shutdown", "slow", 0)
        plan = [warmup, dropped, recovery, closing]
        batches = []
    write_json(output / "load.json", plan)
    provider_port, service_port = free_port(), free_port()
    env = dict(os.environ)
    env.update(A2UI_SIMULATION_STAGE=args.stage, A2UI_SIMULATION_BACKLOG=str(args.provider_backlog),
               A2UI_PROVIDER_CONFIG="/nonexistent-local-simulation", A2UI_LLM_API_KEY="simulation-only",
               A2UI_LLM_ENDPOINT=f"http://127.0.0.1:{provider_port}/chat/completions",
               A2UI_LLM_MODEL="local-simulated", A2UI_LLM_TIMEOUT_SECONDS=str(TIMEOUT),
               A2UI_COMPOSITION_TIMEOUT_MS="25000", A2UI_COMPOSITION_MAX_IN_FLIGHT=str(args.capacity),
               A2UI_CATALOG_PATH=str(ROOT / "shared/catalog/component-catalog.json"),
               NO_PROXY="127.0.0.1,localhost")
    config = {key: env[key] for key in ("A2UI_LLM_ENDPOINT", "A2UI_LLM_MODEL",
              "A2UI_LLM_TIMEOUT_SECONDS", "A2UI_COMPOSITION_TIMEOUT_MS", "A2UI_COMPOSITION_MAX_IN_FLIGHT")}
    write_json(output / "environment.json", {"stage": args.stage, "loadVersion": LOAD_VERSION,
               "loadSha256": hashlib.sha256((output / "load.json").read_bytes()).hexdigest(),
               "python": sys.version, "host": platform.platform(), "cpuCount": os.cpu_count(),
               "configuration": config, "rounds": args.rounds, "providerBacklog": args.provider_backlog,
               "command": [sys.executable, *sys.argv], "realProviderRequests": 0,
               "internalMetrics": "unavailable" if args.stage == "S0" else "request-metrics.jsonl"})
    with tempfile.TemporaryDirectory() as directory, contextlib.ExitStack() as stack:
        env["A2UI_CALCULATION_DB_PATH"] = str(Path(directory) / "test.sqlite3")
        env["A2UI_WORKSPACE_DB_PATH"] = str(Path(directory) / "workspace.sqlite3")
        processes = []
        for name, port, paths in (
            ("provider", provider_port, [output / "load.json", output / "provider.jsonl"]),
            ("backend", service_port, [output / "event-loop.jsonl"]),
        ):
            stream = stack.enter_context((output / (name + ".log")).open("w"))
            proc = subprocess.Popen([sys.executable, __file__, "--child", name, str(port),
                                     *map(str, paths)], env=env, cwd=ROOT, stdout=stream, stderr=stream)
            processes.append(proc)
        stop = threading.Event()
        probe = threading.Thread(target=sample_resources, args=(processes[-1].pid, stop,
                                 output / "resources.jsonl"))
        probe.start()
        base = f"http://127.0.0.1:{service_port}"
        try:
            for _ in range(100):
                if request(base, "/health")["status"] == 200:
                    break
                time.sleep(.1)
            else:
                raise RuntimeError("backend did not start")
            assert compose(base, warmup, args.stage)["correct"]
            if args.lifecycle_only:
                body = json.dumps({"prompt": dropped["prompt"], "currentSurface": dropped["surface"]}).encode()
                sock = socket.create_connection(("127.0.0.1", service_port))
                with sock:
                    sock.sendall(b"POST /compose HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                 b"Content-Type: application/json\r\nContent-Length: " +
                                 str(len(body)).encode() + b"\r\n\r\n" + body)
                    for _ in range(100):
                        time.sleep(.02)
                        if dropped["id"] in (output / "provider.jsonl").read_text():
                            break
                    else:
                        raise RuntimeError("disconnected request did not reach Provider")
                disconnected_at = time.monotonic()
                # The normal ASGI path may finish the abandoned request by cancellation
                # or by its finite provider deadline. Recover after that budget.
                time.sleep(TIMEOUT + .3)
                recovered = compose(base, recovery, args.stage)
                assert recovered["correct"] and recovered["actual"] == "ok"
                with concurrent.futures.ThreadPoolExecutor(max_workers=1) as pool:
                    pending = pool.submit(compose, base, closing, args.stage)
                    for _ in range(100):
                        time.sleep(.02)
                        if closing["id"] in (output / "provider.jsonl").read_text():
                            break
                    else:
                        raise RuntimeError("shutdown request did not reach Provider")
                    shutdown_at = time.monotonic()
                    processes[-1].terminate()
                    completed = pending.result()
                    processes[-1].wait(timeout=10)
                assert completed["correct"] and completed["actual"] == "ok"
                write_json(output / "lifecycle.json", {
                    "clientDisconnectedAt": disconnected_at, "recovery": recovered,
                    "shutdownStartedAt": shutdown_at, "shutdownResult": completed,
                    "backendReturnCode": processes[-1].returncode,
                })
            for round_id, scenario, entries, recovery in batches:
                start = time.monotonic()
                with concurrent.futures.ThreadPoolExecutor(max_workers=60) as pool:
                    futures = [pool.submit(compose, base, entry, args.stage) for entry in entries]
                    time.sleep(.15)
                    business_work = [pool.submit(business, base, f"biz-{round_id}-{scenario}-{i}",
                                                  scenario == "blocked" and i == 0) for i in range(2)]
                    compositions = [f.result() for f in futures]
                    operations = [row for f in business_work for row in f.result()]
                recovered = compose(base, recovery, args.stage)
                result = {"round": round_id, "scenario": scenario, "started": start,
                          "finished": time.monotonic(), "compose": compositions,
                          "business": operations, "recovery": recovered}
                log_event(output / "results.jsonl", result)
                print(round_id, scenario, sum(r["correct"] for r in compositions), "/", len(entries),
                      "business", sum(r["correct"] for r in operations), "/", len(operations),
                      flush=True)
            time.sleep(1)
        finally:
            stop.set()
            probe.join()
            for proc in reversed(processes):
                if proc.poll() is None:
                    proc.terminate()
                    proc.wait(timeout=30)


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--child":
        if sys.argv[2] == "provider":
            provider(int(sys.argv[3]), Path(sys.argv[4]), Path(sys.argv[5]))
        else:
            backend(int(sys.argv[3]), Path(sys.argv[4]))
        return
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", choices=("S0", "A1", "A0"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--capacity", type=int, default=4)
    parser.add_argument("--lifecycle-only", action="store_true")
    parser.add_argument("--scenario", choices=[item[0] for item in SCENARIOS])
    parser.add_argument("--provider-backlog", type=int, default=5)
    run(parser.parse_args())


if __name__ == "__main__":
    main()
