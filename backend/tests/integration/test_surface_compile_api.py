import json
from pathlib import Path
from tempfile import TemporaryDirectory
from types import MappingProxyType
import unittest

try:
    from fastapi.testclient import TestClient
except ImportError:
    TestClient = None
else:
    from backend.agent_service.app import create_agent_app
    from backend.demo_app import create_demo_app

from backend.agent_service.capability_policy import CAPABILITY_STATES, CapabilityPolicy
from backend.agent_service.component_catalog import generate_catalog, json_bytes
from backend.agent_service.layout_plan import layout_plan_from_surface
from backend.agent_service.llm_adapter import UnavailableLlmAdapter
from backend.agent_service.surface_validator import validate_surface_spec


ROOT = Path(__file__).resolve().parents[3]
VALID_SURFACES = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"
INVALID_SURFACES = ROOT / "shared" / "fixtures" / "surface-spec" / "invalid"


def load_surface(name):
    return json.loads((VALID_SURFACES / name).read_text(encoding="utf-8"))


def plan_root(root):
    return {"version": "0.1", "root": root}


class ExplodingAdapter(object):
    def __init__(self):
        self.calls = []

    async def generate_layout_plan(self, instruction, current_surface, effective_catalog, **kwargs):
        self.calls.append((instruction, current_surface, effective_catalog))
        raise AssertionError("deterministic compilation must not call the LLM adapter")


class InvalidSurfaceCompiler(object):
    def compile(self, plan, current_surface):
        return {"version": "0.1", "surfaceId": "main", "root": "missing", "nodes": []}


class FailingCompiler(object):
    def compile(self, plan, current_surface):
        raise RuntimeError("compiler failure")


def disabled_policy(*capabilities):
    states = dict(CAPABILITY_STATES)
    for capability in capabilities:
        states[capability] = False
    return CapabilityPolicy("0.1", MappingProxyType(states))


@unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
class SurfaceCompileApiTest(unittest.TestCase):
    def post(self, client, current, plan, **kwargs):
        return client.post(
            "/surface/compile",
            json={"currentSurface": current, "plan": plan},
            **kwargs
        )

    def assert_error(self, response, code):
        self.assertEqual(response.status_code, 422)
        body = response.json()
        self.assertEqual(set(body), {"error"})
        error = body["error"]
        self.assertEqual(set(error), {"code", "message", "diagnostics"})
        self.assertEqual(error["code"], code)
        self.assertTrue(error["diagnostics"])
        self.assertEqual(error["message"], error["diagnostics"][0])
        self.assertNotIn("surface", body)
        return error

    def test_empty_surface_adds_first_component_deterministically(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        current = load_surface("empty-surface.json")
        plan = layout_plan_from_surface(current)
        plan["root"]["children"].append({"kind": "new", "type": "Clock"})
        with TestClient(application) as client:
            first = self.post(client, current, plan)
            second = self.post(client, current, plan)
        self.assertEqual(first.status_code, 200)
        self.assertEqual(second.status_code, 200)
        self.assertEqual(first.json(), second.json())
        self.assertEqual(set(first.json()), {"surface"})
        surface = first.json()["surface"]
        self.assertEqual(validate_surface_spec(surface), [])
        nodes = {node["id"]: node for node in surface["nodes"]}
        self.assertEqual(nodes[surface["root"]]["type"], "Column")
        self.assertEqual(nodes[surface["root"]]["children"], ["clock-1"])
        self.assertEqual(nodes["clock-1"]["type"], "Clock")
        self.assertEqual(adapter.calls, [])

    def test_existing_layout_preserves_business_ids_and_container_properties(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        current = load_surface("top-bottom.json")
        plan = layout_plan_from_surface(current)
        plan["root"]["children"].append({"kind": "new", "type": "Clock"})
        with TestClient(application) as client:
            response = self.post(client, current, plan)
        self.assertEqual(response.status_code, 200)
        surface = response.json()["surface"]
        self.assertEqual(validate_surface_spec(surface), [])
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Column")
        self.assertEqual(root["gap"], "medium")
        self.assertEqual(
            root["children"], ["calculator-main", "history-main", "clock-1"]
        )
        self.assertEqual(nodes["calculator-main"]["type"], "Calculator")
        self.assertEqual(nodes["history-main"]["type"], "CalculationHistory")
        self.assertNotIn("weight", nodes["calculator-main"])
        self.assertNotIn("weight", nodes["history-main"])
        self.assertEqual(adapter.calls, [])

    def test_existing_leaf_weights_survive_recompilation(self):
        current = load_surface("weighted-highlight.json")
        plan = layout_plan_from_surface(current)
        plan["root"]["children"].append({"kind": "new", "type": "Clock"})
        with TestClient(create_agent_app(ExplodingAdapter())) as client:
            response = self.post(client, current, plan)
        self.assertEqual(response.status_code, 200)
        surface = response.json()["surface"]
        self.assertEqual(validate_surface_spec(surface), [])
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Row")
        self.assertEqual(root["justify"], "start")
        self.assertEqual(nodes["calculator-main"]["weight"], 2)
        self.assertEqual(nodes["history-main"]["weight"], 1)
        self.assertNotIn("weight", nodes["clock-1"])

    def test_repeated_allowed_type_compiles_but_single_instance_is_rejected(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        current = load_surface("empty-surface.json")
        allowed_plan = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "new", "type": "Calculator"},
                {"kind": "new", "type": "Calculator"},
            ],
        })
        single_plan = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "new", "type": "MonitoringPointList"},
                {"kind": "new", "type": "MonitoringPointList"},
            ],
        })
        with TestClient(application) as client:
            allowed = self.post(client, current, allowed_plan)
            single = self.post(client, current, single_plan)
        self.assertEqual(allowed.status_code, 200)
        surface = allowed.json()["surface"]
        self.assertEqual(validate_surface_spec(surface), [])
        calculators = [node for node in surface["nodes"] if node["type"] == "Calculator"]
        self.assertEqual([node["id"] for node in calculators], ["calculator-1", "calculator-2"])
        error = self.assert_error(single, "invalid_layout_plan")
        self.assertTrue(
            any("MonitoringPointList" in item for item in error["diagnostics"])
        )
        self.assertEqual(adapter.calls, [])

    def test_invalid_current_surface_is_rejected_before_compilation(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        current = json.loads(
            (INVALID_SURFACES / "unknown-field.json").read_text(encoding="utf-8")
        )
        plan = layout_plan_from_surface(load_surface("empty-surface.json"))
        with TestClient(application) as client:
            response = self.post(client, current, plan)
        error = self.assert_error(response, "invalid_current_surface")
        self.assertTrue(
            any("forbidden business fields" in item for item in error["diagnostics"])
        )
        self.assertEqual(adapter.calls, [])

    def test_invalid_and_unknown_plan_fields_keep_existing_errors(self):
        current = load_surface("empty-surface.json")
        cases = (
            ("invalid_layout_plan", plan_root({
                "kind": "new", "type": "Calculator", "id": "model-chosen",
            })),
            ("invalid_layout_plan", {
                "version": "0.1",
                "root": {"kind": "layout", "type": "Column", "children": []},
                "extra": True,
            }),
            ("invalid_layout_plan", {
                "version": "9.9",
                "root": {"kind": "layout", "type": "Column", "children": []},
            }),
            ("invalid_layout_plan", plan_root({
                "kind": "layout", "type": "Column", "children": [
                    {"kind": "new", "type": "WeatherCard"},
                ],
            })),
            ("unsupported_layout", plan_root({
                "kind": "layout", "type": "Grid", "children": [],
            })),
            ("unsupported_layout", plan_root({
                "kind": "layout", "type": "Column", "children": [], "columnSpan": 2,
            })),
        )
        application = create_agent_app(ExplodingAdapter())
        with TestClient(application) as client:
            for code, plan in cases:
                with self.subTest(code=code, plan=plan):
                    response = self.post(client, current, plan)
                    error = self.assert_error(response, code)
                    self.assertTrue(error["diagnostics"])

    def test_request_contract_is_closed(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        current = load_surface("empty-surface.json")
        plan = plan_root({"kind": "layout", "type": "Column", "children": []})
        with TestClient(application) as client:
            extra = client.post("/surface/compile", json={
                "currentSurface": current, "plan": plan, "method": "DELETE",
            })
            missing = client.post("/surface/compile", json={"currentSurface": current})
            wrong_plan_type = client.post(
                "/surface/compile", json={"currentSurface": current, "plan": []}
            )
            string_plan = client.post(
                "/surface/compile", json={
                    "currentSurface": current, "plan": json.dumps(plan),
                }
            )
            wrong_current_type = client.post(
                "/surface/compile", json={"currentSurface": [], "plan": plan}
            )
        self.assertEqual(extra.status_code, 422)
        self.assertEqual(missing.status_code, 422)
        self.assertNotIn("surface", extra.json())
        self.assertNotIn("surface", missing.json())
        self.assert_error(wrong_plan_type, "invalid_layout_plan")
        self.assert_error(string_plan, "invalid_layout_plan")
        self.assert_error(wrong_current_type, "invalid_current_surface")
        self.assertEqual(adapter.calls, [])

    def test_deterministic_compile_never_calls_a_provider(self):
        current = load_surface("empty-surface.json")
        plan = layout_plan_from_surface(current)
        plan["root"]["children"].append({"kind": "new", "type": "Clock"})
        exploding = ExplodingAdapter()
        for adapter in (exploding, UnavailableLlmAdapter()):
            with self.subTest(adapter=type(adapter).__name__):
                application = create_agent_app(adapter)
                with TestClient(application) as client:
                    response = self.post(client, current, plan)
                self.assertEqual(response.status_code, 200)
                self.assertEqual(validate_surface_spec(response.json()["surface"]), [])
        self.assertEqual(exploding.calls, [])

    def test_catalog_digest_mismatch_is_rejected_and_matching_digest_accepted(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        digest = application.state.catalog_digest
        self.assertTrue(digest)
        current = load_surface("empty-surface.json")
        plan = plan_root({"kind": "layout", "type": "Column", "children": []})
        with TestClient(application) as client:
            mismatch = self.post(
                client, current, plan,
                headers={"X-A2UI-Catalog-Sha256": "different"},
            )
            matched = self.post(
                client, current, plan,
                headers={"X-A2UI-Catalog-Sha256": digest},
            )
        self.assertEqual(mismatch.status_code, 409)
        self.assertEqual(mismatch.json()["error"]["code"], "catalog_mismatch")
        self.assertNotIn("surface", mismatch.json())
        self.assertEqual(matched.status_code, 200)
        self.assertEqual(adapter.calls, [])

    def test_stricter_policy_rejects_plans_requiring_disabled_capabilities(self):
        empty = load_surface("empty-surface.json")
        cases = (
            (
                "component.select",
                load_surface("top-bottom.json"),
                plan_root({
                    "kind": "layout", "type": "Column", "children": [
                        {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
                    ],
                }),
            ),
            (
                "component.add-remove",
                empty,
                plan_root({
                    "kind": "layout", "type": "Column", "children": [
                        {"kind": "new", "type": "Calculator"},
                    ],
                }),
            ),
            (
                "layout.row-column",
                empty,
                plan_root({"kind": "layout", "type": "Column", "children": []}),
            ),
            (
                "layout.gap-align-justify-weight",
                empty,
                plan_root({
                    "kind": "layout", "type": "Column", "children": [], "gap": "medium",
                }),
            ),
        )
        for capability, current, plan in cases:
            with self.subTest(capability=capability):
                adapter = ExplodingAdapter()
                application = create_agent_app(adapter)
                application.state.capability_policy = disabled_policy(capability)
                with TestClient(application) as client:
                    response = self.post(client, current, plan)
                error = self.assert_error(response, "unsupported_capability")
                self.assertTrue(
                    any(capability in item for item in error["diagnostics"])
                )
                self.assertEqual(adapter.calls, [])

    def test_multiple_disabled_capabilities_are_reported_together(self):
        application = create_agent_app(ExplodingAdapter())
        application.state.capability_policy = disabled_policy(
            "component.add-remove", "layout.row-column"
        )
        current = load_surface("empty-surface.json")
        plan = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "new", "type": "Calculator"},
            ],
        })
        with TestClient(application) as client:
            response = self.post(client, current, plan)
        error = self.assert_error(response, "unsupported_capability")
        self.assertTrue(any("component.add-remove" in item for item in error["diagnostics"]))
        self.assertTrue(any("layout.row-column" in item for item in error["diagnostics"]))

    def test_policy_rejects_removal_of_current_business_leaf(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        application.state.capability_policy = disabled_policy("component.add-remove")
        current = load_surface("top-bottom.json")
        plan = plan_root({"kind": "layout", "type": "Column", "children": []})
        with TestClient(application) as client:
            response = self.post(client, current, plan)
        error = self.assert_error(response, "unsupported_capability")
        self.assertTrue(
            any("component.add-remove" in item for item in error["diagnostics"])
        )
        self.assertEqual(adapter.calls, [])

    def test_plan_validation_errors_are_not_masked_by_disabled_capabilities(self):
        adapter = ExplodingAdapter()
        application = create_agent_app(adapter)
        application.state.capability_policy = disabled_policy(
            "component.select", "component.add-remove", "layout.row-column",
            "layout.gap-align-justify-weight",
        )
        current = load_surface("empty-surface.json")
        with TestClient(application) as client:
            unsupported = self.post(
                client, current,
                plan_root({"kind": "layout", "type": "Grid", "children": []}),
            )
            invalid = self.post(
                client, current,
                plan_root({"kind": "new", "type": "Calculator", "id": "model-chosen"}),
            )
        self.assert_error(unsupported, "unsupported_layout")
        self.assert_error(invalid, "invalid_layout_plan")
        self.assertEqual(adapter.calls, [])

    def test_invalid_compiled_surface_is_rejected(self):
        application = create_agent_app(ExplodingAdapter(), InvalidSurfaceCompiler())
        current = load_surface("empty-surface.json")
        plan = plan_root({"kind": "layout", "type": "Column", "children": []})
        with TestClient(application) as client:
            response = self.post(client, current, plan)
        error = self.assert_error(response, "invalid_compiled_surface")
        self.assertTrue(error["diagnostics"])

    def test_compiler_failure_is_structured(self):
        application = create_agent_app(ExplodingAdapter(), FailingCompiler())
        current = load_surface("empty-surface.json")
        plan = plan_root({"kind": "layout", "type": "Column", "children": []})
        with TestClient(application) as client:
            response = self.post(client, current, plan)
        self.assert_error(response, "composition_failed")

    def test_compile_does_not_create_business_database(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            catalog = generate_catalog({
                "modules": ["local_tools"], "defaultPreset": "local_tools",
            })
            catalog_path = root / "catalog.json"
            catalog_path.write_bytes(json_bytes(catalog))
            database = root / "calculations.sqlite3"
            adapter = ExplodingAdapter()
            application = create_demo_app(
                database, adapter, catalog_path=catalog_path, workspace_database_path=root / "workspace.sqlite3"
            )
            current = load_surface("empty-surface.json")
            plan = layout_plan_from_surface(current)
            plan["root"]["children"].append({"kind": "new", "type": "Clock"})
            with TestClient(application) as client:
                response = self.post(client, current, plan)
            self.assertEqual(response.status_code, 200)
            self.assertEqual(validate_surface_spec(response.json()["surface"]), [])
            self.assertFalse(database.exists())
            self.assertFalse(hasattr(application.state, "calculation_repository"))
            self.assertEqual(adapter.calls, [])


if __name__ == "__main__":
    unittest.main()
