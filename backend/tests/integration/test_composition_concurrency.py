"""Request ownership, admission and lifetime contracts for async composition."""
import asyncio
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

try:
    import httpx2
    from fastapi import FastAPI, Request
except ImportError:
    raise unittest.SkipTest("FastAPI async runtime is not installed")
from backend.agent_service.app import create_agent_app
from backend.agent_service.component_catalog import SHARED, json_bytes
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter, LlmConfig
from backend.agent_service.router import ComposeRequest, cancel_compose, compose as compose_route
from backend.demo_app import create_demo_app
from scripts.generate_widget_assets import assets
from backend.agent_service.component_catalog import read_json
from scripts.run_composition_concurrency import current_surface, envelope


def response_for(identity, model=None):
    return httpx2.Response(200, json={"model": model or identity,
        "choices": [{"message": {"content": json.dumps(envelope(identity, "Column"))}}]})


def client_for(app):
    return httpx2.AsyncClient(transport=httpx2.ASGITransport(app=app), base_url="http://local")


def post(client, prompt, identity):
    return client.post("/compose", json={"prompt": prompt, "currentSurface": current_surface(identity)})


class CompositionConcurrencyTest(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        self.environment = patch.dict(os.environ, {"A2UI_COMPOSITION_MAX_IN_FLIGHT": "2"})
        self.environment.start()
        self.addCleanup(self.environment.stop)

    def adapter(self, handler, timeout=2):
        return ChatCompletionsLlmAdapter(LlmConfig("http://provider.test/chat", "fake-model",
                                                 "credential-value", timeout),
                                         httpx2.MockTransport(handler))

    async def test_disconnect_cancels_provider_and_releases_capacity(self):
        entered = asyncio.Event()
        cleaned = asyncio.Event()

        class BlockingAdapter:
            async def generate_layout_plan(self, prompt, current, catalog, **kwargs):
                entered.set()
                try:
                    await asyncio.sleep(10)
                finally:
                    cleaned.set()
                return {}

        with patch.dict(os.environ, {"A2UI_COMPOSITION_MAX_IN_FLIGHT": "1"}):
            app = create_agent_app(BlockingAdapter())
        disconnected = asyncio.Event()
        delivered = False

        async def receive():
            nonlocal delivered
            if not delivered:
                delivered = True
                return {"type": "http.request", "body": b"", "more_body": False}
            await disconnected.wait()
            return {"type": "http.disconnect"}

        scope = {
            "type": "http", "asgi": {"version": "3.0"}, "http_version": "1.1",
            "method": "POST", "scheme": "http", "path": "/compose", "raw_path": b"/compose",
            "query_string": b"", "headers": [(b"content-type", b"application/json")],
            "server": ("local", 80), "client": ("local", 123),
            "root_path": "", "app": app,
        }
        request = Request(scope, receive)
        payload = ComposeRequest(prompt="客户端断开", currentSurface=current_surface("calc-disconnect"))
        task = asyncio.create_task(compose_route(payload, request))
        await asyncio.wait_for(entered.wait(), 1)
        self.assertEqual(app.state.composition_in_flight, 1)
        disconnected.set()
        with self.assertRaises(asyncio.CancelledError):
            await asyncio.wait_for(task, 1)
        await asyncio.wait_for(cleaned.wait(), 1)
        self.assertEqual(app.state.composition_in_flight, 0)
        self.assertEqual(request.state.composition_metrics.first_failure_code, "composition_cancelled")

    async def test_explicit_cancel_stops_provider_and_releases_capacity(self):
        entered = asyncio.Event()
        cleaned = asyncio.Event()

        class BlockingAdapter:
            async def generate_layout_plan(self, prompt, current, catalog, **kwargs):
                entered.set()
                try:
                    await asyncio.sleep(10)
                finally:
                    cleaned.set()
                return {}

        with patch.dict(os.environ, {"A2UI_COMPOSITION_MAX_IN_FLIGHT": "1"}):
            app = create_agent_app(BlockingAdapter())
        token = "composition-cancel-token"
        never = asyncio.Event()

        async def receive():
            await never.wait()
            return {"type": "http.disconnect"}

        def request_for(headers):
            return Request({
                "type": "http", "asgi": {"version": "3.0"}, "http_version": "1.1",
                "method": "POST", "scheme": "http", "path": "/compose", "raw_path": b"/compose",
                "query_string": b"", "headers": headers,
                "server": ("local", 80), "client": ("local", 123),
                "root_path": "", "app": app,
            }, receive)

        payload = ComposeRequest(prompt="显式取消", currentSurface=current_surface("calc-cancel-api"))
        request = request_for([(b"x-a2ui-composition-token", token.encode())])
        task = asyncio.create_task(compose_route(payload, request))
        await asyncio.wait_for(entered.wait(), 1)
        self.assertEqual(app.state.composition_in_flight, 1)
        result = await cancel_compose(token, request_for([]))
        self.assertEqual(result, {"cancelled": True})
        with self.assertRaises(asyncio.CancelledError):
            await asyncio.wait_for(task, 1)
        await asyncio.wait_for(cleaned.wait(), 1)
        self.assertEqual(app.state.composition_in_flight, 0)
        self.assertNotIn(token, app.state.composition_tasks)
        self.assertEqual(request.state.composition_metrics.first_failure_code, "composition_cancelled")

    async def test_reverse_ownership_and_overload_do_not_enter_provider(self):
        arrived = asyncio.Event()
        release = asyncio.Event()
        release_second = asyncio.Event()
        calls, observed = [], {}

        async def handler(request):
            context = json.loads(json.loads(request.content)["messages"][-1]["content"])
            identity = next(n["id"] for n in context["currentSurface"]["nodes"] if n["type"] == "Calculator")
            calls.append(identity)
            if len(calls) == 2:
                arrived.set()
            if identity == "calc-a":
                await release.wait()
            else:
                await release_second.wait()
            return response_for(identity)

        def observe(payload, metrics, audit):
            identity = next(n["id"] for n in payload.currentSurface["nodes"] if n["type"] == "Calculator")
            observed[identity] = metrics, audit

        adapter = self.adapter(handler)
        with tempfile.TemporaryDirectory() as directory:
            app = create_demo_app(Path(directory) / "temp.sqlite3", adapter,
                                  composition_observer=observe, workspace_database_path=Path(directory) / "workspace.sqlite3")
            async with app.router.lifespan_context(app), client_for(app) as client:
                first = asyncio.create_task(post(client, "same prompt", "calc-a"))
                second = asyncio.create_task(post(client, "same prompt", "calc-b"))
                try:
                    await asyncio.wait_for(arrived.wait(), 1)
                    self.assertEqual(app.state.composition_in_flight, 2)
                    self.assertEqual((await client.get("/health")).status_code, 200)
                    self.assertEqual((await client.get("/api/monitoring/snapshot")).status_code, 200)
                    business = await client.post("/api/calculations", json={"expression": "1+2", "result": 3})
                    self.assertEqual(business.status_code, 201)
                    self.assertEqual((await client.post("/surface/import", json=current_surface("calc-doc"))).status_code, 200)
                    compiled = await client.post("/surface/compile", json={
                        "currentSurface": current_surface("calc-compile"),
                        "plan": {"version": "0.1", "root": envelope("calc-compile", "Row")["root"]},
                    })
                    self.assertEqual(compiled.status_code, 200)
                    overloaded = await post(client, "too many", "calc-c")
                    self.assertEqual(overloaded.status_code, 429)
                    self.assertEqual(overloaded.json()["error"]["code"], "composition_overloaded")
                    self.assertEqual(observed["calc-c"][0].llm_calls, 0)
                    self.assertEqual(observed["calc-c"][0].compiler_calls, 0)
                    release_second.set()
                    result_b = await asyncio.wait_for(second, 1)
                    self.assertEqual(result_b.status_code, 200)
                    self.assertFalse(first.done())
                    self.assertEqual(observed["calc-b"][1].response_model, "calc-b")
                    self.assertEqual(app.state.composition_in_flight, 1)
                    self.assertEqual(sorted(calls), ["calc-a", "calc-b"])
                finally:
                    release.set()
                    release_second.set()
                    result_a = await first
                    await second
                self.assertEqual(result_a.status_code, 200)
                self.assertEqual(observed["calc-a"][1].response_model, "calc-a")
                for identity in ("calc-a", "calc-b"):
                    metrics, audit = observed[identity]
                    self.assertEqual(metrics.llm_calls, 1)
                    self.assertEqual(json.loads(audit.response_content)["root"]["children"][0]["id"], identity)
                self.assertEqual(app.state.composition_in_flight, 0)
                network = adapter.client
            self.assertIsNone(adapter.client)
            self.assertTrue(network.is_closed)

    async def test_total_deadline_cancellation_and_failure_restore_capacity(self):
        entered = asyncio.Event()
        cleaned = asyncio.Event()
        active = 0
        mode = "timeout"

        async def handler(request):
            nonlocal active
            if mode == "success":
                return response_for("calc-ok")
            if mode == "malformed":
                return httpx2.Response(200, text="bad JSON")
            if mode in ("provider-429", "provider-500"):
                return httpx2.Response(int(mode.split("-")[1]))
            if mode == "connect-timeout":
                raise httpx2.ConnectTimeout("simulated slow connection")
            if mode == "invalid-plan":
                return response_for("unknown-existing-id")
            active += 1
            entered.set()
            try:
                await asyncio.sleep(10)
            finally:
                active -= 1
                cleaned.set()

        observed = {}
        with patch.dict(os.environ, {"A2UI_COMPOSITION_MAX_IN_FLIGHT": "1"}):
            app = create_agent_app(self.adapter(handler, timeout=.2),
                                   composition_observer=lambda p, m, o: observed.update({p.prompt: m}))
        async with app.router.lifespan_context(app), client_for(app) as client:
            pending = asyncio.create_task(post(client, "timeout", "calc-timeout"))
            await asyncio.wait_for(entered.wait(), 1)
            self.assertEqual(app.state.composition_in_flight, 1)
            self.assertEqual((await post(client, "overload", "calc-other")).status_code, 429)
            failed = await pending
            self.assertTrue(cleaned.is_set())
            self.assertEqual(active, 0)
            self.assertEqual(failed.json()["error"]["code"], "intent_uncertain")
            self.assertEqual(app.state.composition_in_flight, 0)

            entered.clear()
            cleaned.clear()
            pending = asyncio.create_task(post(client, "cancel", "calc-cancel"))
            await asyncio.wait_for(entered.wait(), 1)
            pending.cancel()
            with self.assertRaises(asyncio.CancelledError):
                await pending
            await asyncio.wait_for(cleaned.wait(), 1)
            self.assertEqual(active, 0)
            self.assertEqual(app.state.composition_in_flight, 0)
            self.assertEqual(observed["cancel"].first_failure_code, "composition_cancelled")

            for mode in ("malformed", "provider-429", "provider-500", "connect-timeout"):
                failed = await post(client, mode, "calc-fault")
                self.assertEqual(failed.status_code, 422)
                self.assertEqual(failed.json()["error"]["code"], "intent_uncertain")
                self.assertEqual(app.state.composition_in_flight, 0)
            mode = "invalid-plan"
            self.assertEqual((await post(client, mode, "calc-fault")).json()["error"]["code"],
                             "invalid_layout_plan")
            self.assertEqual(app.state.composition_in_flight, 0)
            mode = "success"
            with patch.object(app.state.surface_compiler, "compile", side_effect=RuntimeError("injected")):
                failed = await post(client, "compile-fault", "calc-ok")
                self.assertEqual(failed.json()["error"]["code"], "composition_failed")
                self.assertEqual(app.state.composition_in_flight, 0)
            self.assertEqual((await post(client, "recovered", "calc-ok")).status_code, 200)
            self.assertEqual(app.state.composition_in_flight, 0)

    async def test_agent_lifecycle_for_all_module_profiles(self):
        for profile in ("default", "calculation", "local_tools", "monitoring", "empty"):
            with self.subTest(profile=profile), tempfile.TemporaryDirectory() as directory:
                catalog = assets(read_json(SHARED / "catalog/profiles" / (profile + ".json")))
                path = Path(directory) / "catalog.json"
                path.write_bytes(json_bytes(catalog["catalog/component-catalog.json"]))
                adapter = self.adapter(lambda _: httpx2.Response(200))
                app = create_demo_app(Path(directory) / "data.sqlite3", adapter, catalog_path=path,
                                      workspace_database_path=Path(directory) / "workspace.sqlite3")
                async with app.router.lifespan_context(app), client_for(app) as client:
                    network = adapter.client
                    self.assertFalse(network.is_closed)
                    self.assertEqual(adapter.max_connections, 2)
                    self.assertEqual((await client.get("/surface/default")).status_code, 200)
                self.assertTrue(network.is_closed)
                self.assertIsNone(adapter.client)

    def test_capacity_must_be_positive_integer(self):
        for invalid in ("", "0", "-1", "1.5", "foo"):
            with self.subTest(value=invalid), patch.dict(os.environ, {"A2UI_COMPOSITION_MAX_IN_FLIGHT": invalid}):
                with self.assertRaisesRegex(ValueError, "A2UI_COMPOSITION_MAX_IN_FLIGHT"):
                    create_agent_app()
