import json
from pathlib import Path
import unittest

from backend.agent_service.plan_capabilities import (
    CAPABILITY_ADD_REMOVE,
    CAPABILITY_LAYOUT,
    CAPABILITY_LAYOUT_PROPERTIES,
    CAPABILITY_SELECT,
    required_plan_capabilities,
)
from backend.agent_service.surface_validator import validate_surface_spec


ROOT = Path(__file__).resolve().parents[3]
VALID_SURFACES = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"


def load_surface(name):
    return json.loads((VALID_SURFACES / name).read_text(encoding="utf-8"))


def plan_root(root):
    return {"version": "0.1", "root": root}


class RequiredPlanCapabilitiesTest(unittest.TestCase):
    def test_empty_target_requires_only_layout_capability(self):
        current = load_surface("empty-surface.json")
        plan = plan_root({"kind": "layout", "type": "Column", "children": []})
        self.assertEqual(required_plan_capabilities(plan, current), [CAPABILITY_LAYOUT])

    def test_existing_leaf_requires_select_and_not_add_remove_when_none_is_removed(self):
        current = {
            "version": "0.1",
            "surfaceId": "main",
            "root": "root",
            "nodes": [
                {"id": "root", "type": "Column", "children": ["calculator-main"]},
                {"id": "calculator-main", "type": "Calculator"},
            ],
        }
        self.assertEqual(validate_surface_spec(current), [])
        plan = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
            ],
        })
        self.assertEqual(
            required_plan_capabilities(plan, current),
            [CAPABILITY_SELECT, CAPABILITY_LAYOUT],
        )
        self.assertEqual(
            required_plan_capabilities(
                plan_root({"kind": "existing", "id": "calculator-main", "type": "Calculator"}),
                current,
            ),
            [CAPABILITY_SELECT],
        )

    def test_new_leaf_requires_add_remove(self):
        current = load_surface("empty-surface.json")
        self.assertEqual(
            required_plan_capabilities(
                plan_root({"kind": "new", "type": "Calculator"}), current
            ),
            [CAPABILITY_ADD_REMOVE],
        )
        self.assertEqual(
            required_plan_capabilities(
                plan_root({
                    "kind": "layout", "type": "Column", "children": [
                        {"kind": "new", "type": "Calculator"},
                    ],
                }),
                current,
            ),
            [CAPABILITY_ADD_REMOVE, CAPABILITY_LAYOUT],
        )

    def test_omitted_current_business_leaves_require_add_remove(self):
        current = load_surface("top-bottom.json")
        only_calculator = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
            ],
        })
        self.assertEqual(
            required_plan_capabilities(only_calculator, current),
            [CAPABILITY_SELECT, CAPABILITY_ADD_REMOVE, CAPABILITY_LAYOUT],
        )
        both = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
                {"kind": "existing", "id": "history-main", "type": "CalculationHistory"},
            ],
        })
        self.assertEqual(
            required_plan_capabilities(both, current),
            [CAPABILITY_SELECT, CAPABILITY_LAYOUT],
        )
        self.assertEqual(
            required_plan_capabilities(
                plan_root({"kind": "layout", "type": "Column", "children": []}),
                current,
            ),
            [CAPABILITY_ADD_REMOVE, CAPABILITY_LAYOUT],
        )
        self.assertEqual(
            required_plan_capabilities(
                plan_root({"kind": "existing", "id": "calculator-main", "type": "Calculator"}),
                current,
            ),
            [CAPABILITY_SELECT, CAPABILITY_ADD_REMOVE],
        )

    def test_geometry_fields_at_any_depth_require_layout_properties_capability(self):
        current = load_surface("empty-surface.json")
        cases = (
            {"kind": "layout", "type": "Column", "children": [], "gap": "medium"},
            {"kind": "layout", "type": "Column", "children": [], "align": "stretch"},
            {"kind": "layout", "type": "Column", "children": [], "justify": "start"},
            {"kind": "layout", "type": "Column", "children": [
                {"kind": "new", "type": "Clock", "weight": 0},
            ]},
            {"kind": "layout", "type": "Column", "children": [
                {"kind": "layout", "type": "Row", "children": [
                    {"kind": "new", "type": "Clock", "weight": 1},
                ]},
            ]},
        )
        for root in cases:
            with self.subTest(root=root):
                required = required_plan_capabilities(plan_root(root), current)
                self.assertIn(CAPABILITY_LAYOUT_PROPERTIES, required)
        self.assertNotIn(
            CAPABILITY_LAYOUT_PROPERTIES,
            required_plan_capabilities(
                plan_root({"kind": "layout", "type": "Column", "children": []}),
                current,
            ),
        )

    def test_all_requirements_are_ordered_stably_without_duplicates(self):
        current = load_surface("top-bottom.json")
        plan = plan_root({
            "kind": "layout", "type": "Column", "gap": "medium", "children": [
                {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
                {"kind": "new", "type": "Clock"},
            ],
        })
        expected = [
            CAPABILITY_SELECT,
            CAPABILITY_ADD_REMOVE,
            CAPABILITY_LAYOUT,
            CAPABILITY_LAYOUT_PROPERTIES,
        ]
        self.assertEqual(required_plan_capabilities(plan, current), expected)
        self.assertEqual(required_plan_capabilities(plan, current), expected)

    def test_missing_current_surface_does_not_infer_removals(self):
        plan = plan_root({
            "kind": "layout", "type": "Column", "children": [
                {"kind": "new", "type": "Clock"},
            ],
        })
        self.assertEqual(
            required_plan_capabilities(plan, None),
            [CAPABILITY_ADD_REMOVE, CAPABILITY_LAYOUT],
        )


if __name__ == "__main__":
    unittest.main()
