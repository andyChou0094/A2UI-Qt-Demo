#!/usr/bin/env python3
"""Replay the independent monitoring fake-Provider corpus through HTTP and Qt."""
import argparse
import json
import os
from pathlib import Path
import sys
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from fastapi.testclient import TestClient
from backend.agent_service.app import create_agent_app
from backend.agent_service.component_catalog import SHARED, generate_catalog, read_json
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter
from scripts.run_composition_regression import FAKE_CONFIG, replay_qt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-replay-command", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    catalog = generate_catalog(read_json(SHARED / "catalog/profiles/monitoring.json"))
    corpus = read_json(SHARED / "evaluation/monitoring-composition-v1.json")
    current = read_json(SHARED / "layout-presets/empty.json")
    rows = []
    for sample in corpus["samples"]:
        rejected = sample.get("blocked", False)
        envelope = {"decision": "reject" if rejected else "allow",
                    "intentKind": "unsupported_capability" if rejected else "layout",
                    "version": "0.1", "root": sample["root"] or {},
                    "capabilities": ["behavior.action" if rejected else "component.add-remove"]}
        from io import BytesIO
        provider_body = json.dumps({"choices": [{"message": {"content": json.dumps(envelope)}}]}).encode()
        app = create_agent_app(ChatCompletionsLlmAdapter(FAKE_CONFIG), effective_catalog=catalog)
        with TestClient(app) as client, patch("backend.agent_service.llm_adapter.urlopen",
                                                side_effect=lambda *a, **k: BytesIO(provider_body)):
            response = client.post("/compose", json={"prompt": sample["prompt"], "currentSurface": current})
        response_body = response.json()
        passed = response.status_code == sample["status"]
        if response.status_code == 200:
            types = sorted(node["type"] for node in response_body["surface"]["nodes"]
                           if node["type"] not in {"Row", "Column"})
            passed = passed and types == sorted(sample["types"])
        else:
            passed = passed and response_body["error"]["code"] == sample["code"]
        rows.append({"id": sample["id"], "httpPassed": passed, "httpReplay": {
            "id": sample["id"], "prompt": sample["prompt"], "currentSurface": current,
            "httpStatus": response.status_code, "body": response_body}})
    os.environ["A2UI_REPLAY_PROFILE"] = "monitoring"
    qt = replay_qt(rows, args.qt_replay_command)
    for row, sample in zip(rows, corpus["samples"]):
        result = qt.get(row["id"], {})
        row["qt"] = result
        row["passed"] = (row["httpPassed"] and result.get("applied") == (sample["status"] == 200)
                         and result.get("businessStatePreserved") and result.get("themePreserved")
                         and result.get("buttonsRestored") and result.get("diagnosticShown")
                         and (sample["status"] == 200 or result.get("pagePreserved")))
    result = {"catalogVersion": catalog["catalogVersion"], "profile": "monitoring",
              "samples": rows, "passed": sum(bool(row["passed"]) for row in rows),
              "total": len(rows)}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("{}/{} monitoring fake-Provider HTTP/Qt cases passed".format(result["passed"], result["total"]))
    return 0 if result["passed"] == result["total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
