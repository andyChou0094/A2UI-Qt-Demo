#!/usr/bin/env python3
"""Replay the versioned single-call corpus through the production /compose API."""

import argparse
import json
import os
import sys
import time
from datetime import datetime, timezone
from pathlib import Path
from unittest.mock import patch
from urllib.parse import urlsplit
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
CORPUS_PATH = ROOT / "shared" / "evaluation" / "composition-regressions-v1.json"
FIXTURE_ROOT = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from backend.agent_service.capability_policy import load_capability_policy
from backend.agent_service.layout_plan import SurfaceCompiler
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter, LlmConfig, config_from_environment
from scripts.run_llm_acceptance import sensitive_report_reason

STAGES = ("llm", "layoutPlanParser", "compiler", "renderer")
FAKE_CONFIG = LlmConfig("https://example.test/chat/completions", "fake-envelope-v1", "fake-test-credential", 1)


def load_corpus(path=CORPUS_PATH):
    corpus = json.loads(Path(path).read_text(encoding="utf-8"))
    if set(corpus) != {"corpusVersion", "policyVersion", "cases"}:
        raise ValueError("composition corpus fields must be closed")
    policy = load_capability_policy()
    if corpus["corpusVersion"] != "composition-regressions-v1" or corpus["policyVersion"] != policy.policy_version:
        raise ValueError("unsupported composition corpus version")
    if not isinstance(corpus["cases"], list) or not corpus["cases"]:
        raise ValueError("composition corpus cases must be non-empty")
    ids = set()
    required = {"id", "category", "capability", "expressionShape", "fixture", "prompt",
                "realEligible", "fakeResponse", "expected"}
    optional = {"sourceSampleId", "targetPlan", "catalogAlias"}
    for case in corpus["cases"]:
        if set(case) - required - optional or not required.issubset(case):
            raise ValueError("case fields must be closed")
        if case["id"] in ids:
            raise ValueError("duplicate case id")
        ids.add(case["id"])
        if case["category"] not in {"allow", "reject", "uncertain"}:
            raise ValueError("unknown case category")
        if case["capability"] not in set(policy.capabilities) | {"unclassified"}:
            raise ValueError("unknown oracle capability")
        if not isinstance(case["realEligible"], bool) or not isinstance(case["fakeResponse"], dict):
            raise ValueError("invalid replay fields")
        if (case["category"] == "allow") != ("targetPlan" in case):
            raise ValueError("allow cases must provide a semantic oracle")
        fixture = FIXTURE_ROOT / case["fixture"]
        if fixture.parent != FIXTURE_ROOT or not fixture.is_file():
            raise ValueError("unknown surface fixture")
        expected = case["expected"]
        if set(expected) != {"httpStatus", "errorCode", "reason", "firstFailureStage", "calls", "state"}:
            raise ValueError("expected fields must be closed")
        if set(expected["calls"]) != set(STAGES) or expected["calls"]["llm"] != 1:
            raise ValueError("call metrics must be unified")
        if set(expected["state"]) != {"surface", "theme"}:
            raise ValueError("state fields must be closed")
        if case["realEligible"] and "fault" in case["fakeResponse"]:
            raise ValueError("injected faults cannot be real replay samples")
    return corpus


def _surface_signature(surface):
    """Compare layout semantics and business identity independently of generated layout IDs."""
    nodes = {node["id"]: node for node in surface["nodes"]}

    def visit(node_id):
        node = nodes[node_id]
        if node["type"] in {"Row", "Column"}:
            return (node["type"], node.get("weight", 0), node.get("gap", "medium"),
                    node.get("align", "stretch"), node.get("justify", "start"),
                    tuple(visit(child) for child in node["children"]))
        return (node["type"], node_id, node.get("weight", 0))

    return visit(surface["root"])


def _fake_http_response(case):
    fake = case["fakeResponse"]
    if fake.get("fault") == "timeout":
        raise TimeoutError("injected timeout")
    content = "{invalid JSON" if fake.get("fault") == "invalid-json" else json.dumps(fake)
    payload = json.dumps({"choices": [{"message": {"content": content}}]}).encode("utf-8")
    from io import BytesIO
    return BytesIO(payload)


def _run_case(case, config, offline):
    from fastapi.testclient import TestClient
    from backend.agent_service.app import create_agent_app

    current = json.loads((FIXTURE_ROOT / case["fixture"]).read_text(encoding="utf-8"))
    adapter = ChatCompletionsLlmAdapter(config)
    application = create_agent_app(adapter)
    if "catalogAlias" in case:
        application.state.effective_catalog["components"][0]["description"] = case["catalogAlias"]
    expected = case["expected"]
    target = SurfaceCompiler().compile(case["targetPlan"], current) if "targetPlan" in case else None
    with TestClient(application) as client:
        started = time.monotonic()
        if offline:
            with patch("backend.agent_service.llm_adapter.urlopen", side_effect=lambda *a, **k: _fake_http_response(case)):
                response = client.post("/compose", json={"prompt": case["prompt"], "currentSurface": current})
        else:
            response = client.post("/compose", json={"prompt": case["prompt"], "currentSurface": current})
        elapsed = time.monotonic() - started
    metrics = application.state.composition_metrics.snapshot()
    body = response.json()
    surface = body.get("surface")
    error = body.get("error", {})
    # Reports contain only bounded diagnostic codes, never raw model text or Surface data.
    code = error.get("code")
    reason = error.get("reason")
    state = {"surface": "changed" if surface is not None and _surface_signature(surface) != _surface_signature(current)
             else "unchanged", "theme": "unchanged"}
    semantic_match = (surface is not None and target is not None and
                      _surface_signature(surface) == _surface_signature(target))
    semantic_noop = surface is not None and state["surface"] == "unchanged"
    passed = (response.status_code == expected["httpStatus"] and code == expected["errorCode"]
              and reason == expected["reason"] and metrics["calls"] == expected["calls"]
              and metrics["firstFailureStage"] == expected["firstFailureStage"]
              and state == expected["state"]
              and (semantic_match if target is not None else surface is None))
    return {"id": case["id"], "status": "complete", "passed": passed,
            "httpStatus": response.status_code, "errorCode": code, "reason": reason,
            **metrics, "responseSeconds": elapsed, "surfaceProduced": surface is not None,
            "state": state, "semanticMatch": semantic_match, "semanticNoop": semantic_noop}


def summarize(cases, observations):
    by_id = {item["id"]: item for item in observations if item["status"] == "complete"}
    groups = {"all": cases}
    for key in ("category", "expressionShape", "capability"):
        for value in sorted({case[key] for case in cases}):
            groups[key + "=" + value] = [case for case in cases if case[key] == value]
    result = {}
    for name, group in groups.items():
        rows = [by_id[case["id"]] for case in group if case["id"] in by_id]
        allow = [case for case in group if case["category"] == "allow"]
        reject = [case for case in group if case["category"] == "reject"]
        determinate = allow + reject
        false_rejection = sum(by_id[case["id"]]["httpStatus"] == 422 for case in allow if case["id"] in by_id)
        zero_calls = sum(
            all(by_id[case["id"]]["calls"][stage] == 0 for stage in STAGES[1:])
            and not by_id[case["id"]]["surfaceProduced"] for case in reject if case["id"] in by_id)
        uncertain = sum(row["errorCode"] == "intent_uncertain" for row in rows)
        unexpected_uncertain = sum(by_id[case["id"]]["errorCode"] == "intent_uncertain"
                                   for case in determinate if case["id"] in by_id)
        def rate(count, denominator):
            return count / denominator if denominator and rows else None
        result[name] = {"denominator": len(group), "completed": len(rows),
                        "passed": sum(row["passed"] for row in rows),
                        "allowDenominator": len(allow), "falseRejection": false_rejection,
                        "falseRejectionRate": rate(false_rejection, len(allow)),
                        "rejectDenominator": len(reject), "downstreamZeroCalls": zero_calls,
                        "downstreamZeroCallRate": rate(zero_calls, len(reject)),
                        "semanticNoop": sum(row["semanticNoop"] for row in rows),
                        "intentUncertain": uncertain, "intentUncertainRate": rate(uncertain, len(group)),
                        "determinateDenominator": len(determinate), "unexpectedIntentUncertain": unexpected_uncertain,
                        "unexpectedIntentUncertainRate": rate(unexpected_uncertain, len(determinate)),
                        "calls": {stage: sum(row["calls"][stage] for row in rows) for stage in STAGES},
                        "stageSeconds": {stage: sum(row["stageSeconds"][stage] for row in rows) for stage in STAGES}}
    return result


def _evaluation(cases, observations, config, status="complete", reason=None):
    groups = summarize(cases, observations)
    totals = groups["all"]
    gate = (status == "complete" and totals["completed"] == totals["denominator"]
            and totals["passed"] == totals["denominator"] and totals["falseRejection"] == 0
            and totals["downstreamZeroCalls"] == totals["rejectDenominator"]
            and totals["semanticNoop"] == 0 and totals["unexpectedIntentUncertain"] == 0)
    return {"status": status, "reason": reason, "fixedDenominator": len(cases),
            "completedSamples": len(observations), "groups": groups, "observations": observations,
            "modelConfig": ({"endpointHost": urlsplit(config.endpoint).hostname, "model": config.model,
                             "timeoutSeconds": config.timeout_seconds} if config else None),
            "gatePassed": gate}


def run_offline(path=CORPUS_PATH, source_sample=None):
    corpus = load_corpus(path)
    if source_sample:
        corpus["cases"] = [case for case in corpus["cases"] if case.get("sourceSampleId") == source_sample]
        if not corpus["cases"]:
            raise ValueError("source sample not found")
    observations = [_run_case(case, FAKE_CONFIG, True) for case in corpus["cases"]]
    return corpus, observations


def prepare_real_replay(corpus, confirmed=False, max_requests=0):
    cases = [case for case in corpus["cases"] if case["realEligible"]]
    config = config_from_environment()
    reason = None
    if not confirmed:
        reason = "confirmation flag missing"
    elif max_requests < len(cases) or max_requests <= 0:
        reason = "request budget must cover the fixed real denominator"
    elif os.environ.get("A2UI_KEY_ROTATED") != "1":
        reason = "A2UI_KEY_ROTATED=1 is required"
    elif config is None:
        reason = "Provider endpoint, model, or key is missing"
    else:
        catalog = json.loads((ROOT / "shared/catalog/component-catalog.json").read_text(encoding="utf-8"))
        fixture_inputs = [json.loads((FIXTURE_ROOT / case["fixture"]).read_text(encoding="utf-8")) for case in cases]
        if sensitive_report_reason([cases, catalog, fixture_inputs], config.api_key):
            reason = "replay inputs contain sensitive material"
    if reason:
        return _evaluation(cases, [], None, "not_executed", reason)
    observations = []
    try:
        for case in cases:
            observations.append(_run_case(case, config, False))
    except KeyboardInterrupt:
        return _evaluation(cases, observations, config, "incomplete", "operator interrupt")
    return _evaluation(cases, observations, config)


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--corpus", type=Path, default=CORPUS_PATH)
    parser.add_argument("--source-sample", help="replay one historical PB sample")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--run-id", default=None)
    parser.add_argument("--real", action="store_true")
    parser.add_argument("--confirm-real-provider", action="store_true")
    parser.add_argument("--max-real-requests", type=int, default=0)
    args = parser.parse_args(argv)
    corpus, observations = run_offline(args.corpus, args.source_sample)
    offline = _evaluation(corpus["cases"], observations, FAKE_CONFIG)
    real = prepare_real_replay(corpus, confirmed=args.real and args.confirm_real_provider,
                               max_requests=args.max_real_requests)
    if not args.real:
        real["reason"] = "real replay not requested"
    report = {"reportVersion": "composition-regression-report-v1", "runId": args.run_id or str(uuid4()),
              "runAt": datetime.now(timezone.utc).isoformat(), "corpusVersion": corpus["corpusVersion"],
              "policyVersion": corpus["policyVersion"], "offline": offline, "realProvider": real,
              "rendererMeasurement": "backend only; Qt commit and theme verified by frontend tests",
              "enablementGatePassed": offline["gatePassed"] and real["gatePassed"], "apiKeyRecorded": False}
    reason = sensitive_report_reason(report, os.environ.get("A2UI_LLM_API_KEY", ""))
    if reason:
        raise SystemExit(reason)
    payload = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(payload, encoding="utf-8")
    print(payload, end="")
    return 0 if offline["gatePassed"] and (not args.real or real["gatePassed"]) else 1


if __name__ == "__main__":
    raise SystemExit(main())
