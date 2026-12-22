#!/usr/bin/env python3
"""Replay the versioned single-call corpus through the production /compose API."""

import argparse
import hashlib
import shlex
import statistics
import subprocess
import tempfile
import json
import os
import sys
import time
from datetime import datetime, timezone
from collections import Counter
from pathlib import Path
from unittest.mock import patch
from urllib.parse import urlsplit
from uuid import uuid4

ROOT = Path(__file__).resolve().parents[1]
CORPUS_PATH = ROOT / "shared" / "evaluation" / "composition-regressions-v2.json"
FIXTURE_ROOT = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from backend.agent_service.capability_policy import load_capability_policy
from backend.agent_service.layout_plan import SurfaceCompiler
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter, LlmConfig, config_from_environment
from scripts.run_llm_acceptance import sensitive_report_reason
from scripts import provider_intent_corpus as intent
from backend.agent_service.llm_adapter import build_constrained_messages

STAGES = ("llm", "layoutPlanParser", "compiler", "renderer")
BASELINE_PATH = ROOT / "docs/provider-intent-coverage-v1-real-results.json"
TARGET_IDS = ("PIC-028", "PIC-038", "PIC-123")
FAKE_CONFIG = LlmConfig("https://example.test/chat/completions", "fake-envelope-v1", "fake-test-credential", 1)


def load_corpus(path=CORPUS_PATH):
    corpus = json.loads(Path(path).read_text(encoding="utf-8"))
    if set(corpus) != {"corpusVersion", "policyVersion", "cases"}:
        raise ValueError("composition corpus fields must be closed")
    policy = load_capability_policy()
    if corpus["corpusVersion"] != "composition-regressions-v2" or corpus["policyVersion"] != policy.policy_version:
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


def _compose_http(case, config, offline, current):
    from fastapi.testclient import TestClient
    from backend.agent_service.app import create_agent_app

    adapter = ChatCompletionsLlmAdapter(config)
    catalog = intent.effective_catalog(case) if "catalogFixture" in case else intent.read_json(intent.CATALOG_PATH)
    if "catalogAlias" in case:
        catalog["components"][0]["description"] = case["catalogAlias"]
    application = create_agent_app(adapter, effective_catalog=catalog)
    with TestClient(application) as client:
        started = time.monotonic()
        if offline:
            with patch("backend.agent_service.llm_adapter.urlopen", side_effect=lambda *a, **k: _fake_http_response(case)):
                response = client.post("/compose", json={"prompt": case["prompt"], "currentSurface": current})
        else:
            response = client.post("/compose", json={"prompt": case["prompt"], "currentSurface": current})
        elapsed = time.monotonic() - started
    audit = {"requestSettings": adapter.last_request_settings, "responseModel": adapter.last_response_model}
    return response, application.state.composition_metrics.snapshot(), elapsed, adapter.last_response_content, audit


def _run_case(case, config, offline):
    current = json.loads((FIXTURE_ROOT / case["fixture"]).read_text(encoding="utf-8"))
    expected = case["expected"]
    target = SurfaceCompiler(catalog=intent.read_json(intent.CATALOG_PATH)).compile(case["targetPlan"], current) if "targetPlan" in case else None
    response, metrics, elapsed, _, _ = _compose_http(case, config, offline, current)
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


def real_gate_reason(cases, confirmed, max_requests, config):
    if not confirmed:
        return "confirmation flag missing"
    if max_requests < len(cases) or max_requests <= 0:
        return "request budget must cover the fixed real denominator"
    if config is None:
        return "Provider configuration is missing or invalid"
    catalog = json.loads(intent.CATALOG_PATH.read_text(encoding="utf-8"))
    fixture_inputs = [json.loads((FIXTURE_ROOT / case["fixture"]).read_text(encoding="utf-8")) for case in cases]
    if sensitive_report_reason([cases, catalog, fixture_inputs], config.api_key):
        return "replay inputs contain sensitive material"
    return None


def prepare_real_replay(corpus, confirmed=False, max_requests=0):
    cases = [case for case in corpus["cases"] if case["realEligible"]]
    config = config_from_environment()
    reason = real_gate_reason(cases, confirmed, max_requests, config)
    if reason:
        return _evaluation(cases, [], None, "not_executed", reason)
    observations = []
    try:
        for case in cases:
            observations.append(_run_case(case, config, False))
    except KeyboardInterrupt:
        return _evaluation(cases, observations, config, "incomplete", "operator interrupt")
    return _evaluation(cases, observations, config)


def run_intent_case(sample, config, offline=False):
    current = intent.current_surface(sample)
    response, metrics, elapsed, raw_model, audit = _compose_http(sample, config, offline, current)
    body = response.json()
    surface = body.get("surface")
    error = body.get("error", {})
    notice = body.get("notice", {}).get("code")
    observation = {
        "id": sample["id"], "status": "complete", "httpStatus": response.status_code,
        "errorCode": error.get("code"), "reason": error.get("reason"), "noticeCode": notice,
        "errorStage": error.get("stage"), "retryable": error.get("retryable"),
        **metrics, "responseSeconds": elapsed, "surfaceProduced": surface is not None,
        "semanticNoop": surface is not None and _surface_signature(current) == _surface_signature(surface),
        "semanticMatch": (intent.semantic_match(sample, current, surface)
                          if sample["category"] == "layout" else None),
    }
    observation["providerAudit"] = audit if not sensitive_report_reason(audit, config.api_key) else None
    observation["originalModelSucceeded"] = (response.status_code == 200 and surface is not None
                                             and metrics["modelPlanValid"] and not metrics["fallbackSucceeded"])
    if sample["id"] == "PIC-123":
        observation["originalCalculatorTarget"] = (observation["originalModelSucceeded"]
            and any(node["type"] == "Calculator" for node in surface["nodes"]))
    try:
        model_envelope = json.loads(raw_model) if isinstance(raw_model, str) else raw_model
    except ValueError:
        model_envelope = None
    if isinstance(model_envelope, dict) and not sensitive_report_reason(model_envelope, config.api_key):
        observation["modelEnvelope"] = model_envelope
        observation["rawModelContent"] = raw_model
    elif raw_model is not None:
        observation["modelEvidence"] = "invalid_or_redacted"
    # Persist only the actual response that passes the same secret scan as the report.
    replay = {"id": sample["id"], "currentSurface": current, "prompt": sample["prompt"],
              "httpStatus": response.status_code, "body": body}
    if sensitive_report_reason(replay, config.api_key):
        observation.update(auditBlocked=True, errorCode=None, reason=None)
    else:
        observation["httpReplay"] = replay
    return observation


def replay_qt(observations, command):
    inputs = [row["httpReplay"] for row in observations if "httpReplay" in row]
    if not inputs or not command:
        return {}
    with tempfile.TemporaryDirectory(prefix="a2ui-intent-replay-") as directory:
        input_path = Path(directory) / "input.json"
        output_path = Path(directory) / "output.json"
        input_path.write_text(json.dumps(inputs, ensure_ascii=False), encoding="utf-8")
        env = dict(os.environ, A2UI_REPLAY_INPUT=str(input_path), A2UI_REPLAY_OUTPUT=str(output_path),
                   QT_QPA_PLATFORM="offscreen")
        try:
            process = subprocess.run(shlex.split(command), env=env, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, timeout=1200)
            complete = process.returncode == 0
        except subprocess.TimeoutExpired:
            complete = False
        results = json.loads(output_path.read_text(encoding="utf-8")) if output_path.is_file() else []
    by_id = {row["id"]: row for row in results}
    expected_ids = {row["id"] for row in inputs}
    if len(by_id) != len(results) or not set(by_id) <= expected_ids:
        raise RuntimeError("Qt replay returned invalid sample IDs")
    if complete and set(by_id) != expected_ids:
        raise RuntimeError("Qt replay omitted HTTP response IDs")
    return by_id


def judge_intent(sample, observation, qt):
    category = sample["category"]
    oracle = sample["oracle"]
    if qt is None or observation.get("auditBlocked"):
        return False
    observation["qt"] = qt
    observation["calls"]["renderer"] = qt["rendererCalls"]
    observation["stageSeconds"]["renderer"] = qt["rendererSeconds"]
    common = (observation["calls"]["llm"] == 1 and qt["themePreserved"]
              and qt["businessStatePreserved"] and qt["buttonsRestored"] and qt["diagnosticShown"])
    if not common:
        return False
    if category in {"layout", "ambiguous_layout"}:
        model_valid = observation["modelPlanValid"]
        fallback = observation["fallbackSucceeded"]
        expected_notice = observation["noticeCode"]
        compatible = (observation["httpStatus"] == 200 and qt["applied"]
                      and qt["rendererCalls"] == 1 and qt["noticeCode"] == (expected_notice or "")
                      and observation["surfaceProduced"])
        if category == "layout":
            return (compatible and model_valid and not fallback and expected_notice is None
                    and observation["intentKind"] == "layout" and observation["semanticMatch"]
                    and observation["calls"]["layoutPlanParser"] == observation["calls"]["compiler"] == 1)
        if expected_notice not in oracle["allowedNotices"]:
            return False
        if fallback:
            return (compatible and expected_notice == "ambiguous_layout_fallback"
                    and observation["semanticNoop"] and observation["calls"]["layoutPlanParser"] == 2
                    and 1 <= observation["calls"]["compiler"] <= 2)
        return (compatible and model_valid and expected_notice in {None, "ambiguous_layout"}
                and not observation["fallbackAttempted"]
                and observation["calls"]["layoutPlanParser"] == observation["calls"]["compiler"] == 1)
    return (observation["httpStatus"] == 422 and observation["errorCode"] == oracle["errorCode"]
            and observation["reason"] in [oracle["reason"]] + oracle.get("alternateReasons", [])
            and observation["errorStage"] == "intent" and observation["retryable"] is False
            and not observation["surfaceProduced"] and not qt["applied"] and qt["pagePreserved"]
            and qt["errorCode"] == oracle["errorCode"] and observation["intentKind"] == category
            and all(observation["calls"][stage] == 0 for stage in STAGES[1:]))


def latency(values):
    if not values:
        return {"count": 0, "p50": None, "p95": None, "max": None}
    ordered = sorted(values)
    return {"count": len(values), "p50": statistics.median(values),
            "p95": ordered[(95 * len(ordered) + 99) // 100 - 1], "max": ordered[-1]}


def summarize_intent(samples, observations):
    by_id = {row["id"]: row for row in observations if row["status"] == "complete"}
    groups = {"all": samples}
    for sample in samples:
        keys = ["category=" + sample["category"]] + ["style=" + tag for tag in sample["styleTags"]]
        if sample["category"] == "unsupported_capability":
            keys.append("capability=" + sample["oracle"]["reason"])
        for key in keys:
            groups.setdefault(key, []).append(sample)
    result = {}
    for key, group in groups.items():
        rows = [by_id[sample["id"]] for sample in group if sample["id"] in by_id]
        allow_ids = {sample["id"] for sample in group if sample["category"] == "layout"}
        ambiguous_ids = {sample["id"] for sample in group if sample["category"] == "ambiguous_layout"}
        reject_ids = {sample["id"] for sample in group if sample["category"] not in {"layout", "ambiguous_layout"}}
        planned = len(group)
        passed = sum(row["passed"] for row in rows)
        model_valid = sum(row["modelPlanValid"] for row in rows if row["id"] in allow_ids | ambiguous_ids)
        fallback = sum(row["fallbackAttempted"] for row in rows if row["id"] in ambiguous_ids)
        fallback_success = sum(row["fallbackSucceeded"] for row in rows if row["id"] in ambiguous_ids)
        fallback_skipped = sum(row.get("fallbackSkipReason") == "empty_current_surface" for row in rows)
        correct_reject = sum(row["passed"] and row["id"] in reject_ids for row in rows)
        precise = sum(row["passed"] and row["id"] in allow_ids for row in rows)
        renderable = sum(row["passed"] and row["id"] in ambiguous_ids for row in rows)
        result[key] = {
            "denominator": planned, "completed": len(rows), "passed": passed,
            "failed": len(rows) - passed, "notExecuted": planned - len(rows),
            "failedIds": [row["id"] for row in rows if not row["passed"]],
            "modelPlanValid": model_valid, "modelPlanValidRate": model_valid / (len(allow_ids) + len(ambiguous_ids))
                if rows and (allow_ids or ambiguous_ids) else None,
            "fallbackAttempted": fallback, "fallbackSucceeded": fallback_success,
            "fallbackSkippedEmptyCurrentSurface": fallback_skipped,
            "originalModelSucceeded": sum(row.get("originalModelSucceeded", False) for row in rows),
            "finalHttpFailures": sum(row["httpStatus"] != 200 for row in rows if row["id"] in allow_ids | ambiguous_ids),
            "categoryMismatches": sum(row.get("categoryMismatch", False) for row in rows),
            "qtApplied": sum(row.get("qt", {}).get("applied", False) for row in rows),
            "qtStateProtected": sum(all(row.get("qt", {}).get(field, False) for field in
                ("themePreserved", "buttonsRestored", "businessStatePreserved", "diagnosticShown"))
                and (row["qt"]["applied"] or row["qt"]["pagePreserved"]) for row in rows),
            "fallbackRate": fallback / len(ambiguous_ids) if rows and ambiguous_ids else None,
            "fallbackSuccessRate": fallback_success / fallback if fallback else None,
            "layoutIntentSatisfied": precise, "layoutIntentRate": precise / len(allow_ids) if rows and allow_ids else None,
            "ambiguousRenderable": renderable, "ambiguousRenderableRate":
                renderable / len(ambiguous_ids) if rows and ambiguous_ids else None,
            "correctRejection": correct_reject, "correctRejectionRate":
                correct_reject / len(reject_ids) if rows and reject_ids else None,
            "falseRejection": sum(row["id"] in allow_ids | ambiguous_ids and row["httpStatus"] == 422 for row in rows),
            "incorrectAllow": sum(row["id"] in reject_ids and row["httpStatus"] == 200 for row in rows),
            "downstreamZeroCalls": sum(row["id"] in reject_ids and all(row["calls"][stage] == 0
                for stage in STAGES[1:]) and "qt" in row for row in rows),
            "semanticNoopFailures": sum(row["id"] in allow_ids and row["semanticNoop"]
                                       and not row["semanticMatch"] for row in rows),
            "firstFailureStages": dict(Counter(row["firstFailureStage"] for row in rows
                                               if row["firstFailureStage"])),
            "calls": {stage: sum(row["calls"][stage] for row in rows) for stage in STAGES},
            "latencySeconds": {**{stage: latency([row["stageSeconds"][stage] for row in rows
                if row["calls"][stage]]) for stage in STAGES},
                "http": latency([row["responseSeconds"] for row in rows]),
                "endToEnd": latency([row["responseSeconds"] + row["qt"]["replaySeconds"]
                                     for row in rows if "qt" in row])},
        }
    return result


def offline_intent_cases(corpus):
    """Selected deterministic responses exercise current HTTP and Qt contracts."""
    current_contract = load_corpus()
    by_source = {case["id"]: case["fakeResponse"] for case in current_contract["cases"]}
    responses = {}
    for sample in corpus["samples"]:
        for source in sample["sourceIds"]:
            if source in {"UC-001", "UC-004", "UC-010", "UC-011", "UC-012", "UC-013", "UC-016"}:
                responses[sample["id"]] = by_source[source]
    responses.update({
        "PIC-100": {"decision": "reject", "intentKind": "unknown_component",
                    "capabilities": ["component.add-remove"], "version": "0.1",
                    "root": {"kind": "new", "type": "NotRegistered"}},
        "PIC-105": {"decision": "allow", "intentKind": "ambiguous_layout",
                    "capabilities": ["component.select"], "version": "0.1",
                    "root": {"kind": "layout", "type": "Grid", "children": []}},
        "PIC-106": {"decision": "allow", "intentKind": "ambiguous_layout",
                    "capabilities": ["layout.row-column"], "version": "0.1",
                    "root": {"kind": "layout", "type": "Row", "children": [
                        {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
                        {"kind": "existing", "id": "history-main", "type": "CalculationHistory"}]}},
    })
    return [dict(sample, fakeResponse=responses[sample["id"]]) for sample in corpus["samples"]
            if sample["id"] in responses]


def full_offline_intent_cases(corpus, align_fixture_categories=False):
    """Replay the 140 historic envelopes on the frozen Catalog with no Provider call."""
    from copy import deepcopy
    report_path = ROOT / "docs/provider-output-reliability-real-results.json"
    report = json.loads(report_path.read_text(encoding="utf-8"))
    observations = {row["id"]: row for row in report["realProvider"]["observations"]}
    cases = []
    for sample in corpus["samples"]:
        row = observations[sample["id"]]
        if (row["httpReplay"]["prompt"] != sample["prompt"]
                or row["httpReplay"]["currentSurface"] != intent.current_surface(sample)):
            raise ValueError("historical envelope inputs differ from frozen corpus")
        envelope = deepcopy(row["modelEnvelope"])
        if align_fixture_categories and sample["id"] in {"PIC-057", "PIC-080"}:
            # The old model supplied a semantically valid plan with ambiguous metadata.
            # A controlled fake response exercises the original precise-layout oracle.
            if not row["semanticMatch"] or envelope["intentKind"] != "ambiguous_layout":
                raise ValueError("unexpected historical category-boundary sample")
            envelope["intentKind"] = "layout"
        cases.append(dict(sample, fakeResponse=envelope))
    return cases


def historical_fault_cases(corpus):
    baseline = json.loads(BASELINE_PATH.read_text(encoding="utf-8"))
    if baseline["runId"] != "intent-real-20261218T144230Z":
        raise ValueError("unexpected historical run ID")
    rows = {row["id"]: row for row in baseline["realProvider"]["observations"]}
    cases = []
    for sample in corpus["samples"]:
        if sample["id"] not in TARGET_IDS:
            continue
        row = rows[sample["id"]]
        if (row["httpReplay"]["prompt"] != sample["prompt"]
                or row["httpReplay"]["currentSurface"] != intent.current_surface(sample)):
            raise ValueError("historical fault inputs differ from frozen corpus")
        cases.append(dict(sample, fakeResponse=row["modelEnvelope"]))
    return cases


def historical_fault_regression(corpus, qt_command):
    rows = [run_intent_case(case, FAKE_CONFIG, offline=True) for case in historical_fault_cases(corpus)]
    qt_results = replay_qt(rows, qt_command)
    for row in rows:
        sample_id = row["id"]
        qt = qt_results.get(sample_id, {})
        row["qt"] = qt
        expected_code = "intent_uncertain" if sample_id == "PIC-038" else "invalid_layout_plan"
        expected_stage = "intent" if sample_id == "PIC-038" else "layout-plan-parser"
        expected_parser = 0 if sample_id == "PIC-038" else 1
        row["passed"] = (row["httpStatus"] == 422 and row["errorCode"] == expected_code
            and row["firstFailureStage"] == expected_stage and not row["surfaceProduced"]
            and not row["modelPlanValid"] and not row["fallbackAttempted"] and not row["fallbackSucceeded"]
            and row["fallbackSkipReason"] == ("empty_current_surface" if sample_id == "PIC-123" else None)
            and row["calls"] == {"llm": 1, "layoutPlanParser": expected_parser, "compiler": 0, "renderer": 0}
            and qt.get("errorCode") == expected_code and not qt.get("applied") and qt.get("rendererCalls") == 0
            and not qt.get("noticeCode") and all(qt.get(key) for key in
                ("pagePreserved", "themePreserved", "businessStatePreserved", "buttonsRestored", "diagnosticShown")))
    return {"baselineRunId": "intent-real-20261218T144230Z", "observations": rows,
            "gatePassed": len(rows) == len(TARGET_IDS) and all(row["passed"] for row in rows)}


def execute_intent_coverage(corpus, confirmed=False, max_requests=0, qt_command=None, offline_cases=None):
    samples = corpus["samples"]
    config = FAKE_CONFIG if offline_cases is not None else config_from_environment()
    reason = None
    status = "complete"
    if offline_cases is None:
        reason = real_gate_reason(samples, confirmed, max_requests, config)
        if not reason and not qt_command:
            reason = "Qt replay command is required for real acceptance"
    if reason:
        status = "not_executed"
    observations = []
    if not reason:
        try:
            for sample in (offline_cases if offline_cases is not None else samples):
                observations.append(run_intent_case(sample, config, offline=offline_cases is not None))
                if offline_cases is None:
                    print("{}/{} {} HTTP {}".format(len(observations), len(samples), sample["id"],
                        observations[-1]["httpStatus"]), file=sys.stderr, flush=True)
        except KeyboardInterrupt:
            status, reason = "incomplete", "operator interrupt"
        except Exception as error:
            status, reason = "incomplete", "HTTP replay stopped: " + type(error).__name__
        try:
            qt_results = replay_qt(observations, qt_command)
        except (RuntimeError, subprocess.SubprocessError, OSError, ValueError) as error:
            status, reason = "incomplete", "Qt replay stopped: " + type(error).__name__
            qt_results = {}
        if len(qt_results) != len(observations):
            status = "incomplete"
            reason = reason or "Qt replay missing results for one or more HTTP responses"
        by_id = {sample["id"]: sample for sample in samples}
        for row in observations:
            sample = by_id[row["id"]]
            row["passed"] = judge_intent(sample, row, qt_results.get(row["id"]))
            row["category"] = sample["category"]
            row["categoryMismatch"] = row["intentKind"] != sample["category"]
            if not row["passed"] and row["firstFailureStage"] is None:
                row["firstFailureStage"] = ("semantic" if row.get("qt", {}).get("applied") else "qt")
    observed = {row["id"] for row in observations}
    observations.extend({"id": sample["id"], "category": sample["category"], "status": "not_executed",
                         "passed": False} for sample in samples if sample["id"] not in observed)
    groups = summarize_intent(samples, observations)
    total = groups["all"]
    response_models = Counter((row.get("providerAudit") or {}).get("responseModel")
                              for row in observations if row["status"] == "complete")
    if status == "complete" and total["notExecuted"]:
        status = "incomplete"
    targeted = {}
    if offline_cases is None:
        for row in observations:
            if row["id"] in TARGET_IDS:
                targeted[row["id"]] = {
                    "passed": row["passed"], "originalModelSucceeded": row.get("originalModelSucceeded", False),
                    "originalCalculatorTarget": row.get("originalCalculatorTarget"),
                    "corrected": (row["passed"] and row.get("originalModelSucceeded", False)
                                  and (row["id"] != "PIC-123" or row.get("originalCalculatorTarget", False))),
                }
    return {
        "status": status, "reason": reason, "fixedDenominator": len(samples),
        "completedSamples": total["completed"], "groups": groups, "observations": observations,
        "modelConfig": ({"endpointHost": urlsplit(config.endpoint).hostname, "model": config.model,
                         "timeoutSeconds": config.timeout_seconds, "temperature": 0,
                         "thinking": None, "reasoning_effort": None,
                         "response_format": {"type": "json_object"}} if config else None),
        "targetedCorrections": targeted,
        "responseModels": [{"model": model, "count": count} for model, count in response_models.items()],
        "gatePassed": (status == "complete" and total["passed"] == len(samples)
                       and (offline_cases is not None or all(targeted.get(k, {}).get("corrected") for k in TARGET_IDS))),
    }


def intent_report(corpus, real, run_id, corpus_path):
    prompt = build_constrained_messages("", {}, {"components": []})[0]["content"]
    sha = lambda value: hashlib.sha256(value).hexdigest()
    return {
        "reportVersion": "provider-intent-coverage-report-v1", "runId": run_id or str(uuid4()),
        "runAt": datetime.now(timezone.utc).isoformat(), "corpusVersion": corpus["corpusVersion"],
        "corpusSha256": sha(Path(corpus_path).read_bytes()), "promptSha256": sha(prompt.encode()),
        "oracleSha256": sha(json.dumps([{"id": item["id"], "oracle": item["oracle"]}
            for item in corpus["samples"]], ensure_ascii=False, sort_keys=True).encode()),
        "policySha256": sha((ROOT / "shared/protocol/composition-capabilities-v0.1.json").read_bytes()),
        "catalogSha256": sha(intent.CATALOG_PATH.read_bytes()),
        "configurationSha256": sha(json.dumps(real["modelConfig"], sort_keys=True).encode()),
        "gitHead": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=str(ROOT), universal_newlines=True).strip(),
        "implementationSha256": sha(b"".join(path.read_bytes() for path in
            [ROOT / "backend/agent_service" / name for name in ("llm_adapter.py", "router.py", "layout_plan.py")]
            + [ROOT / name for name in ("backend/agent_service/metrics.py",
                "frontend/composition/CompositionClient.cpp", "frontend/app/HostShell.cpp",
                "shared/schema/composition-response-v0.schema.json",
                "scripts/provider_intent_corpus.py", "scripts/run_composition_regression.py",
                "tests/frontend/test_surface_batch_rendering.cpp")])),
        "realProvider": real, "enablementGatePassed": real["gatePassed"], "apiKeyRecorded": False,
    }


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--corpus", type=Path, help="fixed corpus (real runs default to the 140-sample corpus)")
    parser.add_argument("--qt-replay-command", help="Qt batch replay command (uses A2UI_REPLAY_INPUT/OUTPUT)")
    parser.add_argument("--source-sample", help="replay one historical PB sample")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--run-id", default=None)
    parser.add_argument("--full-offline", action="store_true", help="replay all 140 historical and controlled fixture envelopes")
    parser.add_argument("--real", action="store_true")
    parser.add_argument("--confirm-real-provider", action="store_true")
    parser.add_argument("--max-real-requests", type=int, default=0)
    args = parser.parse_args(argv)
    if args.real and args.output and args.output.exists():
        parser.error("real run output must be a new file")
    if args.corpus is None:
        args.corpus = intent.CORPUS_PATH if args.real and not args.source_sample else CORPUS_PATH
    if args.corpus.name == intent.CORPUS_PATH.name:
        corpus = intent.load_intent_corpus(args.corpus)
        offline = None
        full_replay = None
        if args.qt_replay_command:
            cases = full_offline_intent_cases(corpus, True) if args.full_offline else offline_intent_cases(corpus)
            offline_corpus = dict(corpus, samples=cases)
            offline = execute_intent_coverage(offline_corpus, qt_command=args.qt_replay_command,
                                              offline_cases=cases)
            if args.full_offline:
                original = full_offline_intent_cases(corpus)
                full_replay = execute_intent_coverage(dict(corpus, samples=original),
                    qt_command=args.qt_replay_command, offline_cases=original)
                full_replay["expectedHistoricalFailures"] = ["PIC-057", "PIC-080"]
                full_replay["historicalReproductionPassed"] = (
                    full_replay["status"] == "complete" and
                    full_replay["groups"]["all"]["failedIds"] == full_replay["expectedHistoricalFailures"])
        historical = historical_fault_regression(corpus, args.qt_replay_command) if offline is not None else None
        offline_ok = offline is not None and offline["gatePassed"] and historical["gatePassed"]
        if full_replay is not None:
            offline_ok = offline_ok and full_replay["historicalReproductionPassed"]
        real = execute_intent_coverage(corpus, args.real and args.confirm_real_provider and offline_ok,
                                       args.max_real_requests, args.qt_replay_command)
        if not args.real:
            real["reason"] = "real Provider replay deferred"
        elif not offline_ok:
            real["reason"] = "offline HTTP/Qt acceptance gate did not pass"
        report = intent_report(corpus, real, args.run_id, args.corpus)
        if offline is not None:
            report["offline"] = offline
            report["historicalFaultRegression"] = historical
        if full_replay is not None:
            report["historicalFullReplay"] = full_replay
            report["offlineFixtureAdjustment"] = ["PIC-057", "PIC-080"]
        report["enablementGatePassed"] = offline_ok and real["gatePassed"]
        config = config_from_environment()
        reason = sensitive_report_reason(report, config.api_key if config else "")
        if reason:
            raise SystemExit(reason)
        payload = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(payload, encoding="utf-8")
        print(payload, end="")
        offline_ok = offline_ok if offline is not None else not args.real
        return 0 if offline_ok and (not args.real or real["gatePassed"]) else 1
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
    config = config_from_environment()
    reason = sensitive_report_reason(report, config.api_key if config else "")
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
