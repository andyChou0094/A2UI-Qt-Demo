import json
from pathlib import Path
import unittest
from unittest.mock import Mock, patch

try:
    import httpx2
    from fastapi.testclient import TestClient
except ImportError:
    TestClient = None
else:
    from backend.agent_service.app import create_agent_app

from backend.agent_service.layout_plan import CompositionError, SurfaceCompiler, parse_layout_plan
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter, LlmConfig


ROOT = Path(__file__).resolve().parents[3]


def load_surface(name):
    return json.loads(
        (ROOT / "shared" / "fixtures" / "surface-spec" / "valid" / name).read_text(
            encoding="utf-8"
        )
    )


def load_plan(name):
    return json.loads((ROOT / "shared" / "fixtures" / "layout-plan" / "valid" / name)
                      .read_text(encoding="utf-8"))


class CapturingAdapter(object):
    def __init__(self, plan, error=None):
        self.plan = plan
        self.error = error
        self.calls = []

    async def generate_layout_plan(self, instruction, current_surface, effective_catalog, **kwargs):
        self.calls.append((instruction, current_surface, effective_catalog))
        if self.error is not None:
            raise self.error
        return self.plan


class CapturingCompiler(object):
    def __init__(self):
        self.calls = []

    def compile(self, plan, current_surface):
        self.calls.append((plan, current_surface))
        return current_surface


def composition_response(decision, capabilities, plan=None):
    response = {
        "decision": decision,
        "intentKind": "layout" if decision == "allow" else "unsupported_capability",
        "capabilities": capabilities,
        "version": "0.1",
        "root": {},
    }
    if plan is not None:
        response.update(plan)
    return response


@unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
class ComposeApiTest(unittest.TestCase):
    def compose_with_model(self, prompt, envelope, current=None, fault=None, catalog_alias=None):
        current = current or load_surface("top-bottom.json")
        content = envelope if isinstance(envelope, str) else json.dumps(envelope)
        llm = Mock(return_value=httpx2.Response(200, json={
            "choices": [{"message": {"content": content}}]}), side_effect=fault)
        adapter = ChatCompletionsLlmAdapter(LlmConfig(
            "https://example.test/chat/completions", "fake-model", "test-key", 1
        ), httpx2.MockTransport(llm))
        compiler = Mock(wraps=SurfaceCompiler())
        observed = []
        application = create_agent_app(adapter, compiler,
                                       composition_observer=lambda p, m, o: observed.append(m))
        if catalog_alias:
            application.state.effective_catalog["components"][0]["description"] = catalog_alias
        with patch(
            "backend.agent_service.router.parse_layout_plan", wraps=parse_layout_plan
        ) as parser, TestClient(application) as client:
            response = client.post("/compose", json={"prompt": prompt, "currentSurface": current})
        self.assertEqual(llm.call_count, 1)
        metrics = observed[0]
        self.assertEqual(metrics.llm_calls, 1)
        self.assertEqual(metrics.layout_plan_parser_calls, parser.call_count)
        self.assertEqual(metrics.compiler_calls, compiler.compile.call_count)
        self.assertEqual(metrics.renderer_calls, 0)
        return response, compiler, metrics

    def test_width_ratio_reaches_parser_and_compiler_with_original_plan(self):
        plan = load_plan("weighted-highlight.json")
        response, compiler, metrics = self.compose_with_model(
            "调整第一行计算器和计算历史组件宽度比 2:1",
            composition_response("allow", ["layout.gap-align-justify-weight"], plan),
        )
        self.assertEqual(response.status_code, 200)
        self.assertEqual(metrics.layout_plan_parser_calls, 1)
        compiler.compile.assert_called_once_with(plan, load_surface("top-bottom.json"))
        surface = response.json()["surface"]
        nodes = {node["id"]: node for node in surface["nodes"]}
        self.assertEqual(nodes[surface["root"]]["type"], "Row")
        self.assertEqual(nodes[surface["root"]]["children"], ["calculator-main", "history-main"])
        self.assertEqual(nodes["calculator-main"]["weight"], 2)
        self.assertEqual(nodes["history-main"]["weight"], 1)

    def test_component_add_remove_and_position_and_catalog_name_collision(self):
        current = load_surface("top-bottom.json")
        existing = load_plan("top-bottom.json")["root"]["children"]
        cases = [
            ("添加一个时钟", "component.add-remove", existing + [{"kind": "new", "type": "Clock"}],
             ["Calculator", "CalculationHistory", "Clock"], None),
            ("移除计算历史", "component.add-remove", existing[:1], ["Calculator"], None),
            ("把历史记录放左边，计算器放右边", "component.select", existing[::-1],
             ["CalculationHistory", "Calculator"], None),
            ("将蓝色背景监控放右边，历史记录放左边", "component.select", existing[::-1],
             ["CalculationHistory", "Calculator"], "蓝色背景监控"),
        ]
        for prompt, capability, children, types, alias in cases:
            with self.subTest(prompt=prompt):
                plan = {"version": "0.1", "root": {"kind": "layout", "type": "Row", "children": children}}
                response, compiler, metrics = self.compose_with_model(
                    prompt, composition_response("allow", [capability], plan), current,
                    catalog_alias=alias,
                )
                self.assertEqual(response.status_code, 200)
                self.assertEqual(metrics.layout_plan_parser_calls, 1)
                compiler.compile.assert_called_once_with(plan, current)
                surface = response.json()["surface"]
                nodes = {node["id"]: node for node in surface["nodes"]}
                self.assertEqual([nodes[id_]["type"] for id_ in nodes[surface["root"]]["children"]], types)
                for child in children:
                    if child["kind"] == "existing":
                        self.assertIn(child["id"], nodes)

    def test_real_adapter_boundary_rejects_or_fails_without_downstream_calls(self):
        plan = load_plan("weighted-highlight.json")
        cases = [
            ("把两个组件左右排列并改变背景色", composition_response(
                "reject", ["layout.row-column", "appearance.style"], plan),
             None, "unsupported_capability", "appearance.style"),
            ("使用 Grid 并重新排列", composition_response(
                "reject", ["layout.row-column", "layout.grid-dock-splitter-wrap-overlay-responsive"]),
             None, "unsupported_layout", "layout.grid-dock-splitter-wrap-overlay-responsive"),
            ("调整布局", dict(composition_response("allow", ["layout.row-column"], plan), extra=True),
             None, "intent_uncertain", "intent.uncertain"),
            ("调整布局", composition_response("allow", ["unknown.capability"], plan),
             None, "intent_uncertain", "intent.uncertain"),
            ("调整布局", "{invalid", None, "intent_uncertain", "intent.uncertain"),
            ("调整布局", None, TimeoutError("timeout"), "intent_uncertain", "intent.uncertain"),
        ]
        for prompt, envelope, fault, code, reason in cases:
            with self.subTest(code=code, envelope=envelope):
                response, compiler, metrics = self.compose_with_model(prompt, envelope, fault=fault)
                self.assertEqual(response.status_code, 422)
                self.assertEqual(response.json()["error"]["code"], code)
                self.assertEqual(response.json()["error"]["reason"], reason)
                self.assertNotIn("surface", response.json())
                self.assertEqual(metrics.layout_plan_parser_calls, 0)
                compiler.compile.assert_not_called()
                self.assertEqual(metrics.first_failure_stage, "llm" if fault or isinstance(envelope, str) else "intent")

    def test_invalid_allow_dsl_stops_at_parser(self):
        for root in (None, {}, {"kind": "layout", "type": [], "children": []},
                     {"kind": "layout", "type": "Row", "children": [
                         {"kind": "existing", "id": "calculator-main", "type": "Calculator", "weight": "2"}
                     ]}):
            with self.subTest(root=root):
                envelope = composition_response("allow", ["layout.row-column"], {"version": "0.1", "root": root})
                response, compiler, metrics = self.compose_with_model("横向排列", envelope)
                self.assertEqual(response.json()["error"]["code"], "invalid_layout_plan")
                self.assertEqual(metrics.layout_plan_parser_calls, 1)
                compiler.compile.assert_not_called()

    def test_pb_048_is_rejected_after_one_llm_call_before_parser_and_compiler(self):
        current = load_surface("top-bottom.json")
        adapter = CapturingAdapter(composition_response("reject", ["appearance.style"]))
        compiler = CapturingCompiler()
        observed = []
        application = create_agent_app(adapter, compiler,
                                       composition_observer=lambda p, m, o: observed.append(m))
        with TestClient(application) as client:
            response = client.post(
                "/compose",
                json={
                    "prompt": "给页面设置蓝色背景和自定义字体",
                    "currentSurface": current,
                },
            )
        self.assertEqual(response.status_code, 422)
        self.assertEqual(response.json(), {
            "error": {
                "code": "unsupported_capability",
                "message": (
                    "Requested capability appearance.style is not supported; "
                    "no new page was applied"
                ),
                "diagnostics": [
                    "Requested capability appearance.style is not supported; "
                    "no new page was applied"
                ],
                "stage": "intent",
                "reason": "appearance.style",
                "retryable": False,
            }
        })
        self.assertEqual(len(adapter.calls), 1)
        self.assertEqual(observed[0].layout_plan_parser_calls, 0)
        self.assertEqual(compiler.calls, [])
        self.assertNotIn("surface", response.json())

    def test_pure_unsupported_layout_keeps_compatible_error_mapping(self):
        current = load_surface("top-bottom.json")
        adapter = CapturingAdapter(composition_response(
            "reject", ["layout.grid-dock-splitter-wrap-overlay-responsive"]
        ))
        compiler = CapturingCompiler()
        with TestClient(create_agent_app(adapter, compiler)) as client:
            response = client.post(
                "/compose",
                json={"prompt": "使用 Grid 让历史记录跨两列", "currentSurface": current},
            )
        error = response.json()["error"]
        self.assertEqual(response.status_code, 422)
        self.assertEqual(error["code"], "unsupported_layout")
        self.assertEqual(error["stage"], "intent")
        self.assertEqual(
            error["reason"], "layout.grid-dock-splitter-wrap-overlay-responsive"
        )
        self.assertFalse(error["retryable"])
        self.assertEqual(len(adapter.calls), 1)
        self.assertEqual(compiler.calls, [])

    def test_layout_and_non_layout_closed_capabilities_map_to_capability_error(self):
        current = load_surface("top-bottom.json")
        adapter = CapturingAdapter(composition_response(
            "reject", ["appearance.style", "layout.grid-dock-splitter-wrap-overlay-responsive"]
        ))
        compiler = CapturingCompiler()
        with TestClient(create_agent_app(adapter, compiler)) as client:
            response = client.post(
                "/compose",
                json={
                    "prompt": "使用 Grid，并把页面背景改成蓝色",
                    "currentSurface": current,
                },
            )
        error = response.json()["error"]
        self.assertEqual(response.status_code, 422)
        self.assertEqual(error["code"], "unsupported_capability")
        self.assertEqual(error["reason"], "appearance.style")
        self.assertEqual(len(adapter.calls), 1)
        self.assertEqual(compiler.calls, [])

    def test_negated_style_and_supported_layout_continue_existing_chain(self):
        current = load_surface("top-bottom.json")
        plan = json.loads(
            (ROOT / "shared" / "fixtures" / "layout-plan" / "valid" / "top-bottom.json").read_text(
                encoding="utf-8"
            )
        )
        adapter = CapturingAdapter(composition_response("allow", ["layout.row-column"], plan))
        with TestClient(create_agent_app(adapter)) as client:
            response = client.post(
                "/compose",
                json={
                    "prompt": "不要修改字体，只把两个组件上下排列",
                    "currentSurface": current,
                },
            )
        self.assertEqual(response.status_code, 200)
        self.assertEqual(len(adapter.calls), 1)

    def test_success_returns_one_complete_valid_target_surface(self):
        current = load_surface("top-bottom.json")
        plan = json.loads(
            (ROOT / "shared" / "fixtures" / "layout-plan" / "valid" / "top-bottom.json").read_text(
                encoding="utf-8"
            )
        )
        adapter = CapturingAdapter(composition_response("allow", ["layout.row-column"], plan))
        with TestClient(create_agent_app(adapter)) as client:
            response = client.post(
                "/compose", json={"prompt": "上下排列", "currentSurface": current}
            )
        self.assertEqual(response.status_code, 200)
        self.assertEqual(set(response.json()), {"surface"})
        surface = response.json()["surface"]
        self.assertEqual(set(surface), {"version", "surfaceId", "root", "nodes"})
        self.assertEqual(surface["surfaceId"], "main")
        self.assertEqual(len(adapter.calls), 1)
        instruction, passed_surface, catalog = adapter.calls[0]
        self.assertEqual(instruction, "上下排列")
        self.assertEqual(passed_surface, current)
        self.assertEqual(catalog["catalogVersion"], "0.2")

    def test_unsupported_layout_and_invalid_plan_are_structured_errors(self):
        current = load_surface("empty-surface.json")
        cases = (
            (
                {"version": "0.1", "root": {"kind": "layout", "type": "Grid", "children": []}},
                "unsupported_layout",
            ),
            ({"version": "0.1", "root": {"kind": "new", "type": "Calculator", "id": "bad"}},
             "invalid_layout_plan"),
        )
        for plan, expected_code in cases:
            with self.subTest(expected_code=expected_code):
                adapter = CapturingAdapter(composition_response("allow", ["layout.row-column"], plan))
                with TestClient(create_agent_app(adapter)) as client:
                    response = client.post(
                        "/compose", json={"prompt": "compose", "currentSurface": current}
                    )
                self.assertEqual(response.status_code, 422)
                self.assertEqual(response.json()["error"]["code"], expected_code)
                self.assertTrue(response.json()["error"]["diagnostics"])

    def test_request_contract_is_closed(self):
        current = load_surface("empty-surface.json")
        adapter = CapturingAdapter({
            "version": "0.1",
            "root": {"kind": "layout", "type": "Column", "children": []},
        })
        with TestClient(create_agent_app(adapter)) as client:
            response = client.post(
                "/compose",
                json={"prompt": "empty", "currentSurface": current, "method": "DELETE"},
            )
        self.assertEqual(response.status_code, 422)
        self.assertEqual(adapter.calls, [])

    def test_synonym_style_request_is_rejected_by_one_llm_response(self):
        current = load_surface("top-bottom.json")
        adapter = CapturingAdapter(composition_response("reject", ["appearance.style"]))
        compiler = CapturingCompiler()
        with TestClient(create_agent_app(adapter, compiler)) as client:
            response = client.post(
                "/compose", json={"prompt": "把页面背景调成蓝色", "currentSurface": current}
            )
        self.assertEqual(response.status_code, 422)
        self.assertEqual(response.json()["error"]["code"], "unsupported_capability")
        self.assertEqual(len(adapter.calls), 1)
        self.assertEqual(compiler.calls, [])

    def test_llm_failure_is_uncertain_and_keeps_all_downstream_calls_zero(self):
        current = load_surface("top-bottom.json")
        adapter = CapturingAdapter(None, CompositionError("intent_uncertain", ["timeout"]))
        compiler = CapturingCompiler()
        observed = []
        application = create_agent_app(adapter, compiler,
                                       composition_observer=lambda p, m, o: observed.append(m))
        with TestClient(application) as client:
            response = client.post(
                "/compose", json={"prompt": "这个页面看起来如何", "currentSurface": current}
            )
        self.assertEqual(response.status_code, 422)
        error = response.json()["error"]
        self.assertEqual(error["code"], "intent_uncertain")
        self.assertEqual(error["stage"], "intent")
        self.assertEqual(error["reason"], "intent.uncertain")
        self.assertTrue(error["retryable"])
        self.assertNotIn("surface", response.json())
        self.assertEqual(len(adapter.calls), 1)
        self.assertEqual(observed[0].layout_plan_parser_calls, 0)
        self.assertEqual(compiler.calls, [])


if __name__ == "__main__":
    unittest.main()
