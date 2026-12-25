import tempfile
import time
import unittest.mock
from pathlib import Path

from backend.agent_service.component_catalog import SHARED, json_bytes, read_json
from scripts.generate_widget_assets import assets

try:
    from fastapi.testclient import TestClient
    from backend.demo_app import create_demo_app
except ImportError:
    TestClient = None


class FakeProvider:
    def __init__(self, root=None, blocked=False):
        self.root = root
        self.blocked = blocked
        self.catalog = None

    async def generate_layout_plan(self, prompt, current, catalog, **kwargs):
        self.catalog = catalog
        return {
            "decision": "reject" if self.blocked else "allow",
            "intentKind": "unsupported_capability" if self.blocked else "layout",
            "capabilities": ["behavior.action" if self.blocked else "component.add-remove"],
            "version": "0.1", "root": {} if self.blocked else self.root,
        }


@unittest.skipUnless(TestClient, "FastAPI runtime unavailable")
class WidgetProfilesTest(unittest.TestCase):
    def test_enabled_profiles(self):
        for profile in ("default", "local_tools", "calculation", "monitoring", "empty", "legacy"):
            with self.subTest(profile=profile), tempfile.TemporaryDirectory() as directory:
                output = assets(read_json(SHARED / ("catalog/profiles/" + profile + ".json")))
                path = Path(directory) / "catalog.json"
                catalog = output["catalog/component-catalog.json"]
                path.write_bytes(json_bytes(catalog))
                db = Path(directory) / "calculations.sqlite3"
                app = create_demo_app(db, catalog_path=path, workspace_database_path=Path(directory) / "workspace.sqlite3")
                with TestClient(app) as client:
                    health = client.get("/health").json()
                    self.assertEqual(health["modules"], catalog["modules"])
                    self.assertEqual(client.get("/surface/default").json()["surface"], output["default-surface.json"])
                    self.assertEqual(client.post("/surface/import", json=output["default-surface.json"]).status_code, 200)
                    self.assertEqual(client.post("/surface/export", json=output["default-surface.json"]).status_code, 200)
                    self.assertEqual(client.post("/surface/import", json=output["default-surface.json"],
                        headers={"X-A2UI-Catalog-Sha256": "different"}).status_code, 409)
                    self.assertEqual(client.get("/api/calculations/summary").status_code,
                                     200 if "calculation" in catalog["modules"] else 404)
                    self.assertEqual(client.get("/api/monitoring/snapshot").status_code,
                                     200 if "monitoring" in catalog["modules"] else 404)
                    if "monitoring" in catalog["modules"]:
                        snapshot = client.get("/api/monitoring/snapshot").json()
                        self.assertEqual(len(snapshot["points"]), 3)
                        self.assertEqual(client.post("/api/monitoring/alarms/missing/acknowledge").status_code, 404)
                        self.assertEqual(snapshot["thresholds"]["humidity"], {"low": 40, "high": 75})
                        service = app.state.monitoring_service
                        with unittest.mock.patch.object(service, "_reading",
                                side_effect=lambda point, metric: 30 if metric == "temperature" else 75):
                            service.advance()
                        snapshot = client.get("/api/monitoring/snapshot").json()
                        self.assertEqual(len(snapshot["alarms"]), 6)
                        if snapshot["alarms"]:
                            url = "/api/monitoring/alarms/{}/acknowledge".format(snapshot["alarms"][0]["id"])
                            first = client.post(url).json()
                            second = client.post(url).json()
                            self.assertEqual(first["revision"], second["revision"])
                            self.assertEqual(first["thresholds"], snapshot["thresholds"])
                            self.assertEqual(first["alarms"][0], dict(snapshot["alarms"][0], acknowledged=True))
                    self.assertEqual(db.exists(), "calculation" in catalog["modules"])
                    if profile == "empty":
                        self.assertEqual(client.post("/surface/import", json=read_json(SHARED / "layout-presets/legacy.json")).status_code, 422)

    def test_alarm_acknowledgement_rejects_previous_backend_instance(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.json"
            path.write_bytes(json_bytes(assets(read_json(SHARED / "catalog/profiles/monitoring.json"))
                                         ["catalog/component-catalog.json"]))
            app = create_demo_app(catalog_path=path, workspace_database_path=Path(directory) / "workspace.sqlite3")
            with TestClient(app) as client:
                initial = client.get("/api/monitoring/snapshot").json()["instanceId"]
            with TestClient(app) as client:
                current = client.get("/api/monitoring/snapshot").json()
                self.assertNotEqual(initial, current["instanceId"])
                self.assertEqual(client.post("/api/monitoring/alarms/1/acknowledge",
                    headers={"X-A2UI-Monitoring-Instance": initial}).status_code, 409)

    def test_monitoring_advances_without_reading(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.json"
            path.write_bytes(json_bytes(assets(read_json(SHARED / "catalog/profiles/monitoring.json"))
                                         ["catalog/component-catalog.json"]))
            app = create_demo_app(catalog_path=path, workspace_database_path=Path(directory) / "workspace.sqlite3")
            with TestClient(app) as client:
                initial = client.get("/api/monitoring/snapshot").json()["revision"]
                time.sleep(4.1)
                latest = client.get("/api/monitoring/snapshot").json()["revision"]
                self.assertGreater(latest, initial)
            time.sleep(0.1)
            self.assertEqual(app.state.monitoring_service.snapshot()["revision"], latest)

    def test_monitoring_fake_provider_corpus(self):
        corpus = read_json(SHARED / "evaluation/monitoring-composition-v1.json")
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "catalog.json"
            path.write_bytes(json_bytes(assets(read_json(SHARED / "catalog/profiles/monitoring.json"))
                                      ["catalog/component-catalog.json"]))
            for sample in corpus["samples"]:
                with self.subTest(id=sample["id"]):
                    adapter = FakeProvider(sample.get("root"), sample.get("blocked", False))
                    app = create_demo_app(llm_adapter=adapter, catalog_path=path,
                                          workspace_database_path=Path(directory) / "workspace.sqlite3")
                    with TestClient(app) as client:
                        current = read_json(SHARED / "layout-presets/empty.json")
                        response = client.post("/compose", json={"prompt": sample["prompt"], "currentSurface": current})
                        self.assertEqual(response.status_code, sample["status"])
                        self.assertEqual(adapter.catalog["modules"], ["monitoring"])
                        if response.status_code == 200:
                            self.assertEqual(sorted(n["type"] for n in response.json()["surface"]["nodes"]
                                                    if n["type"] not in {"Row", "Column"}), sorted(sample["types"]))
                        else:
                            self.assertEqual(response.json()["error"]["code"], sample["code"])
