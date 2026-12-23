import json
from pathlib import Path
import unittest

from backend.agent_service.layout_plan import layout_plan_from_surface


ROOT = Path(__file__).resolve().parents[3]
SURFACES = ROOT / "shared/fixtures/surface-spec/valid"
EXPECTED = ROOT / "shared/fixtures/layout-plan/from-surface"


class LayoutPlanFromSurfaceFixtureTest(unittest.TestCase):
    def test_shared_conversion_fixtures_match_backend_conversion(self):
        surfaces = sorted(SURFACES.glob("*.json"))
        self.assertEqual(len(surfaces), 7)
        for surface_path in surfaces:
            with self.subTest(surface=surface_path.name):
                surface = json.loads(surface_path.read_text(encoding="utf-8"))
                expected = json.loads(
                    (EXPECTED / surface_path.name).read_text(encoding="utf-8")
                )
                self.assertEqual(layout_plan_from_surface(surface), expected)


if __name__ == "__main__":
    unittest.main()
