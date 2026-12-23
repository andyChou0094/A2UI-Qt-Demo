import json
from pathlib import Path
import unittest

from backend.agent_service.layout_plan import SurfaceCompiler, layout_plan_from_surface
from backend.agent_service.surface_validator import validate_surface_spec


ROOT = Path(__file__).resolve().parents[3]
VALID_SURFACES = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def business_nodes(surface):
    return {
        node["id"]: node
        for node in surface["nodes"]
        if node["type"] not in {"Row", "Column"}
    }


class LayoutPlanEditCompilationTest(unittest.TestCase):
    def compile_twice(self, compiler, plan, current):
        first = compiler.compile(plan, current)
        second = compiler.compile(plan, current)
        self.assertEqual(first, second)
        self.assertEqual(validate_surface_spec(first), [])
        return first

    def assert_business_identity(self, source, target, removed=()):
        before = business_nodes(source)
        after = business_nodes(target)
        for node_id in removed:
            self.assertNotIn(node_id, after)
        for node_id, node in before.items():
            if node_id in removed:
                continue
            self.assertIn(node_id, after)
            self.assertEqual(after[node_id]["type"], node["type"])
            self.assertEqual(after[node_id].get("weight"), node.get("weight"))
        return after

    def test_every_valid_surface_roundtrips_through_plan_and_compiler(self):
        compiler = SurfaceCompiler()
        surfaces = sorted(VALID_SURFACES.glob("*.json"))
        self.assertEqual(len(surfaces), 7)
        for path in surfaces:
            with self.subTest(surface=path.name):
                current = load(path)
                plan = layout_plan_from_surface(current)
                surface = self.compile_twice(compiler, plan, current)
                after = self.assert_business_identity(current, surface)
                self.assertEqual(set(after), set(business_nodes(current)))

    def test_insert_new_leaf_preserves_existing_ids_weights_and_properties(self):
        compiler = SurfaceCompiler()
        current = load(VALID_SURFACES / "weighted-highlight.json")
        plan = layout_plan_from_surface(current)
        plan["root"]["children"].insert(1, {"kind": "new", "type": "Clock"})
        surface = self.compile_twice(compiler, plan, current)
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Row")
        self.assertEqual(root["justify"], "start")
        self.assertEqual(
            root["children"], ["calculator-main", "clock-1", "history-main"]
        )
        self.assert_business_identity(current, surface)
        self.assertEqual(nodes["calculator-main"]["weight"], 2)
        self.assertEqual(nodes["history-main"]["weight"], 1)
        self.assertNotIn("weight", nodes["clock-1"])

    def test_move_existing_leaf_across_containers_preserves_identity_and_properties(self):
        compiler = SurfaceCompiler()
        current = load(VALID_SURFACES / "nested-2x2.json")
        plan = layout_plan_from_surface(current)
        top = plan["root"]["children"][0]
        bottom = plan["root"]["children"][1]
        bottom["children"].append(top["children"].pop(0))
        surface = self.compile_twice(compiler, plan, current)
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Column")
        self.assertEqual(root["gap"], "medium")
        top_node = nodes[root["children"][0]]
        bottom_node = nodes[root["children"][1]]
        self.assertEqual(top_node["type"], "Row")
        self.assertEqual(top_node["gap"], "medium")
        self.assertEqual(top_node["children"], ["stats-main"])
        self.assertEqual(bottom_node["type"], "Row")
        self.assertEqual(bottom_node["gap"], "medium")
        self.assertEqual(
            bottom_node["children"], ["history-main", "notes-main", "calculator-main"]
        )
        self.assert_business_identity(current, surface)

    def test_delete_leaf_removes_only_target_and_preserves_container_weights(self):
        compiler = SurfaceCompiler()
        current = load(VALID_SURFACES / "sidebar.json")
        plan = layout_plan_from_surface(current)
        left = plan["root"]["children"][0]
        left["children"] = [
            child for child in left["children"] if child.get("id") != "clock-main"
        ]
        surface = self.compile_twice(compiler, plan, current)
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Row")
        self.assertEqual(root["gap"], "large")
        self.assertEqual(root["justify"], "start")
        left_node = nodes[root["children"][0]]
        right_node = nodes[root["children"][1]]
        self.assertEqual(left_node["gap"], "small")
        self.assertEqual(left_node["weight"], 1)
        self.assertEqual(left_node["children"], ["stats-main"])
        self.assertEqual(right_node["gap"], "medium")
        self.assertEqual(right_node["weight"], 3)
        self.assertEqual(right_node["children"], ["calculator-main", "history-main"])
        self.assert_business_identity(current, surface, removed=("clock-main",))
        self.assertNotIn("clock-main", nodes)

    def test_wrap_existing_leaf_with_new_orthogonal_container_preserves_identity(self):
        compiler = SurfaceCompiler()
        current = load(VALID_SURFACES / "weighted-highlight.json")
        plan = layout_plan_from_surface(current)
        wrapped = plan["root"]["children"][0]
        plan["root"]["children"][0] = {
            "kind": "layout",
            "type": "Column",
            "weight": wrapped["weight"],
            "children": [
                {"kind": "existing", "id": wrapped["id"], "type": wrapped["type"]},
                {"kind": "new", "type": "Clock"},
            ],
        }
        surface = self.compile_twice(compiler, plan, current)
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Row")
        self.assertEqual(root["justify"], "start")
        wrapper = nodes[root["children"][0]]
        self.assertEqual(wrapper["type"], "Column")
        self.assertEqual(wrapper["weight"], 2)
        self.assertEqual(wrapper["children"], ["calculator-main", "clock-1"])
        self.assertEqual(nodes["calculator-main"]["type"], "Calculator")
        self.assertNotIn("weight", nodes["calculator-main"])
        self.assertEqual(nodes["history-main"]["type"], "CalculationHistory")
        self.assertEqual(nodes["history-main"]["weight"], 1)
        self.assertNotIn("weight", nodes["clock-1"])

    def test_root_business_leaf_roundtrip_and_outer_wrap_preserve_identity(self):
        compiler = SurfaceCompiler()
        current = {
            "version": "0.1",
            "surfaceId": "main",
            "root": "calculator-main",
            "nodes": [{"id": "calculator-main", "type": "Calculator"}],
        }
        self.assertEqual(validate_surface_spec(current), [])
        plan = layout_plan_from_surface(current)
        self.assertEqual(
            plan["root"],
            {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
        )
        roundtrip = self.compile_twice(compiler, plan, current)
        self.assertEqual(roundtrip["root"], "calculator-main")
        self.assertEqual(
            roundtrip["nodes"], [{"id": "calculator-main", "type": "Calculator"}]
        )
        wrapped_plan = {
            "version": "0.1",
            "root": {
                "kind": "layout",
                "type": "Row",
                "children": [
                    {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
                    {"kind": "new", "type": "Clock"},
                ],
            },
        }
        wrapped = self.compile_twice(compiler, wrapped_plan, current)
        nodes = {node["id"]: node for node in wrapped["nodes"]}
        self.assertEqual(nodes[wrapped["root"]]["type"], "Row")
        self.assertEqual(
            nodes[wrapped["root"]]["children"], ["calculator-main", "clock-1"]
        )
        self.assertEqual(nodes["calculator-main"]["type"], "Calculator")

    def test_empty_root_container_accepts_first_insert_deterministically(self):
        compiler = SurfaceCompiler()
        current = load(VALID_SURFACES / "empty-surface.json")
        plan = layout_plan_from_surface(current)
        plan["root"]["children"].append({"kind": "new", "type": "Clock"})
        surface = self.compile_twice(compiler, plan, current)
        nodes = {node["id"]: node for node in surface["nodes"]}
        root = nodes[surface["root"]]
        self.assertEqual(root["type"], "Column")
        self.assertEqual(root["children"], ["clock-1"])
        self.assertEqual(nodes["clock-1"]["type"], "Clock")


if __name__ == "__main__":
    unittest.main()
