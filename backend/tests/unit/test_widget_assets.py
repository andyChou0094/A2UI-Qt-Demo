import json
import tempfile
import unittest
from pathlib import Path

from backend.agent_service.component_catalog import (
    SHARED, generate_catalog, json_bytes, load_catalog_snapshot, read_json,
)
from backend.agent_service.layout_plan import SurfaceCompiler, CompositionError
from backend.agent_service.surface_validator import validate_surface_spec
from scripts.generate_widget_assets import assets
from backend.business.monitoring.service import MonitoringService


class WidgetAssetsTest(unittest.TestCase):
    def test_generated_assets_match_default_and_all_profiles(self):
        for path in sorted((SHARED / "catalog/profiles").glob("*.json")):
            with self.subTest(profile=path.stem):
                result = assets(read_json(path))
                catalog = result["catalog/component-catalog.json"]
                rule = result["schema/layout-plan-v0.schema.json"]["$defs"]["businessType"]
                types = [item["type"] for item in catalog["components"]]
                self.assertEqual(rule, {"enum": types} if types else {"not": {}})
                self.assertEqual(rule, result["schema/surface-spec-v0.schema.json"]["$defs"]
                                 ["businessNode"]["properties"]["type"])
                self.assertFalse(validate_surface_spec(result["default-surface.json"], catalog=catalog))
                if path.stem == "default":
                    for name, document in result.items():
                        self.assertEqual((SHARED / name).read_bytes(), json_bytes(document))

    def test_invalid_configuration_and_duplicate_effective_type(self):
        with self.assertRaises(ValueError):
            generate_catalog({"modules": ["monitoring", "monitoring"], "defaultPreset": "monitoring"})
        with self.assertRaises(ValueError):
            generate_catalog({"modules": ["missing"], "defaultPreset": "empty"})
        catalog = generate_catalog({"modules": ["monitoring"], "defaultPreset": "monitoring"})
        catalog["components"].append(catalog["components"][0])
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.json"
            path.write_bytes(json_bytes(catalog))
            with self.assertRaises(ValueError):
                load_catalog_snapshot(path)

    def test_extension_metadata_generates_and_compiles_without_core_type_changes(self):
        from unittest.mock import patch
        module = read_json(SHARED / "fixtures/widget-integration/inspection_example.json")
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "catalog/modules").mkdir(parents=True)
            (root / "catalog/modules/inspection_example.json").write_bytes(json_bytes(module))
            with patch("backend.agent_service.component_catalog.SHARED", root):
                catalog = generate_catalog({"modules": ["inspection_example"], "defaultPreset": "empty"})
            compiler = SurfaceCompiler(catalog=catalog)
            plan = {"version": "0.1", "root": {"kind": "layout", "type": "Row", "children": [
                {"kind": "new", "type": "InspectionInput"},
                {"kind": "new", "type": "LegacyInspectionPanel"}]}}
            first = compiler.compile(plan)
            self.assertFalse(validate_surface_spec(first, catalog=catalog))
            self.assertEqual(first, compiler.compile(plan))
            plan["root"]["children"].append({"kind": "new", "type": "LegacyInspectionPanel"})
            with self.assertRaises(CompositionError):
                compiler.compile(plan)

    def test_monitoring_types_and_multiplicity(self):
        catalog = generate_catalog({"modules": ["monitoring"], "defaultPreset": "monitoring"})
        compiler = SurfaceCompiler(catalog=catalog)
        for name in ("MonitoringPointList", "EnvironmentOverview", "EnvironmentTrend", "AlarmList", "AlarmDetail"):
            plan = {"version": "0.1", "root": {"kind": "new", "type": name}}
            self.assertFalse(validate_surface_spec(compiler.compile(plan), catalog=catalog))
        for name in ("MonitoringPointList", "AlarmDetail"):
            plan = {"version": "0.1", "root": {"kind": "layout", "type": "Row",
                "children": [{"kind": "new", "type": name}] * 2}}
            with self.assertRaises(CompositionError):
                compiler.compile(plan)
        with self.assertRaises(CompositionError):
            compiler.compile({"version": "0.1", "root": {"kind": "new", "type": "Calculator"}})


class MonitoringModelTest(unittest.TestCase):
    def test_seed_clock_bounds_and_independent_observation(self):
        from datetime import datetime, timezone
        clock = lambda: datetime(2026, 1, 1, tzinfo=timezone.utc)
        first = MonitoringService(seed=4, clock=clock, instance_id="test-instance")
        second = MonitoringService(seed=4, clock=clock, instance_id="test-instance")
        self.assertEqual(first.snapshot(), second.snapshot())
        start = first.snapshot()
        self.assertEqual(first.snapshot(), start)
        for _ in range(250):
            first.advance()
        updated = first.snapshot()
        self.assertEqual(updated["revision"], start["revision"] + 250)
        self.assertEqual(len(updated["points"]), 3)
        self.assertTrue(all(len(point["trend"]) == 60 for point in updated["points"]))
        self.assertLessEqual(len(updated["alarms"]), 50)
        self.assertNotEqual(start["points"], updated["points"])
        alarm_id = updated["alarms"][0]["id"]
        confirmed = first.acknowledge(alarm_id)
        self.assertEqual(confirmed["revision"], updated["revision"] + 1)
        self.assertEqual(first.acknowledge(alarm_id), confirmed)
        self.assertEqual(updated["points"], confirmed["points"])
        with self.assertRaises(KeyError):
            first.acknowledge("missing")
