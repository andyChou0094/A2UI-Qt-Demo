#!/usr/bin/env python3
"""Run real local Backend/Qt module profiles and save visual smoke evidence."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from backend.agent_service.component_catalog import SHARED, json_bytes, read_json
from scripts.generate_widget_assets import assets


def free_port():
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        return listener.getsockname()[1]


def run_profile(profile, qt, runtime, output):
    with tempfile.TemporaryDirectory(prefix="a2ui-profile-") as directory:
        local = Path(directory)
        generated = assets(read_json(SHARED / ("catalog/profiles/" + profile + ".json")))
        for name, document in generated.items():
            path = local / name
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(json_bytes(document))
        catalog_path = local / "catalog/component-catalog.json"
        port = free_port()
        base_url = "http://127.0.0.1:{}".format(port)
        environment = dict(os.environ, A2UI_CATALOG_PATH=str(catalog_path),
                           A2UI_DEFAULT_SURFACE_PATH=str(local / "default-surface.json"),
                           A2UI_CALCULATION_DB_PATH=str(local / "calculations.sqlite3"),
                           A2UI_WORKSPACE_DB_PATH=str(local / "workspace.sqlite3"),
                           A2UI_PROVIDER_CONFIG=str(local / "missing.env"),
                           A2UI_LLM_API_KEY="", A2UI_LLM_ENDPOINT="", A2UI_LLM_MODEL="")
        with (local / "backend.log").open("w+") as log:
            server = subprocess.Popen([sys.executable, "-m", "uvicorn", "backend.demo_app:app",
                                       "--host", "127.0.0.1", "--port", str(port)],
                                      cwd=ROOT, env=environment, stdout=log, stderr=log)
            try:
                for _ in range(50):
                    try:
                        with urlopen(base_url + "/health", timeout=.2) as response:
                            health = json.load(response)
                        break
                    except OSError:
                        if server.poll() is not None:
                            raise RuntimeError("Backend startup failed")
                        time.sleep(.1)
                else:
                    raise RuntimeError("Backend health unavailable")
                assert health["catalogSha256"] == hashlib.sha256(catalog_path.read_bytes()).hexdigest()
                assert health["modules"] == generated["catalog/component-catalog.json"]["modules"]
                rows = []
                cases = [(scale, 900, 700, None) for scale in ("1.00", "1.25", "1.50")]
                if profile == "default":
                    cases += [("1.00", 1280, 800, None),
                              ("1.25", 900, 700, SHARED / "fixtures/surface-spec/valid/sidebar.json"),
                              ("1.50", 900, 700, SHARED / "fixtures/surface-spec/valid/nested-2x2.json")]
                if profile == "monitoring":
                    cases += [("1.00", 1280, 800, None)]
                for scale, width, height, surface in cases:
                    suffix = surface.stem if surface else "default"
                    destination = output / profile / ("{}-{}x{}-{}".format(scale, width, height, suffix))
                    destination.mkdir(parents=True, exist_ok=True)
                    child = dict(environment, QT_QPA_PLATFORM="offscreen", QT_SCALE_FACTOR=scale,
                                 QT_PLUGIN_PATH=str(runtime / "plugins"),
                                 LD_LIBRARY_PATH=str(runtime / "lib"),
                                 A2UI_CALCULATION_API_BASE_URL=base_url,
                                 A2UI_COMPOSITION_API_BASE_URL=base_url,
                                 A2UI_DEMO_SCREENSHOT_WIDTH=str(width),
                                 A2UI_DEMO_SCREENSHOT_HEIGHT=str(height),
                                 A2UI_DEMO_SCREENSHOT_DIR=str(destination),
                                 A2UI_DEMO_SCREENSHOT_SURFACE_PATH=str(surface) if surface else "")
                    result = subprocess.run([str(qt)], env=child, cwd=ROOT, stdout=subprocess.PIPE,
                                            stderr=subprocess.STDOUT, timeout=20)
                    image = destination / "dynamic-host.png"
                    if result.returncode or not image.is_file() or not image.stat().st_size:
                        raise RuntimeError("Qt smoke failed for {}: {}".format(profile, result.stdout.decode(errors="replace")))
                    rows.append({"profile": profile, "scale": scale, "size": [width, height],
                                 "preset": suffix, "modules": health["modules"],
                                 "catalogSha256": health["catalogSha256"],
                                 "screenshot": str(image.relative_to(output)),
                                 "warnings": result.stdout.decode(errors="replace").splitlines()})
                return rows
            finally:
                server.terminate()
                try:
                    server.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    server.kill()
                    server.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve()
    profiles = ("default", "legacy", "local_tools", "calculation", "monitoring", "empty")
    with ThreadPoolExecutor(max_workers=3) as executor:
        futures = [executor.submit(run_profile, profile, args.qt.resolve(), args.runtime.resolve(), output)
                   for profile in profiles]
        rows = [row for future in futures for row in future.result()]
    (output / "smoke-results.json").write_bytes(json_bytes(rows))
    print("{} real Backend/Qt visual smoke cases passed".format(len(rows)))


if __name__ == "__main__":
    main()
