#!/usr/bin/env python3
"""Budgeted real Provider and live multi-HostShell HTTP/Qt evaluation."""
import argparse
import asyncio
from collections import Counter
import hashlib
import json
import math
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter, LlmConfig, config_from_environment
from backend.agent_service.surface_validator import validate_surface_spec
from scripts import provider_intent_corpus as intent
from scripts.generate_widget_assets import assets
from scripts.run_composition_concurrency import free_port, log_event, request, sample_resources, write_json
from scripts.run_composition_regression import judge_intent, _surface_signature, latency
from scripts.run_llm_acceptance import sensitive_report_reason

# 24 normal admissions, two 8-client bursts with 4 slots each.
WAVES = [
    ["PIC-001"], ["PIC-048"],
    ["PIC-012", "PIC-105"], ["PIC-027", "PIC-090"], ["PIC-054", "PIC-109"],
    ["PIC-016", "PIC-021", "PIC-106", "PIC-041"],
    ["PIC-028", "PIC-036", "PIC-111", "PIC-091"],
    ["PIC-058", "PIC-067", "PIC-129", "PIC-049"],
    ["PIC-076", "PIC-080", "PIC-123", "PIC-100"],
    ["PIC-029", "PIC-079", "PIC-115", "PIC-052", "PIC-022", "PIC-107", "PIC-092", "PIC-127"],
    ["PIC-051", "PIC-078", "PIC-124", "PIC-050", "PIC-068", "PIC-031", "PIC-093", "PIC-130"],
]
CAPACITY = 4
BUDGET = 32


def safe_event(path, record, key):
    if sensitive_report_reason(record, key):
        log_event(path, {"id": record.get("id"), "auditBlocked": True, "at": time.monotonic()})
    else:
        log_event(path, record)


def read_events(path):
    return [json.loads(line) for line in path.read_text().splitlines()] if path.is_file() else []


def request_plan():
    corpus = intent.load_intent_corpus()
    samples = {sample["id"]: sample for sample in corpus["samples"]}
    result = []
    for i, ids in enumerate(WAVES, 1):
        rows = []
        for sample_id in ids:
            sample = samples[sample_id]
            assert sample["catalogFixture"] == "default"
            rows.append({**sample, "currentSurface": intent.current_surface(sample)})
        result.append({"id": f"wave-{i:02d}", "concurrency": len(rows), "samples": rows})
    return result


def child(port, directory, offline):
    import httpx2
    import uvicorn
    from backend.agent_service.layout_plan import CompositionError
    from backend.demo_app import create_demo_app

    config = (LlmConfig("http://local-simulation.test/chat", "historic-envelope-simulation",
                        "test-key", 5) if offline else config_from_environment())
    if config is None:
        raise RuntimeError("Provider configuration missing")
    plan = json.loads((directory / "plan.json").read_text())
    by_prompt = {sample["prompt"]: sample for group in plan for sample in group["samples"]}
    assert len(by_prompt) == sum(len(group["samples"]) for group in plan)
    transport = None
    if offline:
        historical = json.loads((ROOT / "docs/provider-output-reliability-real-results.json").read_text())
        envelopes = {row["id"]: row["modelEnvelope"] for row in historical["realProvider"]["observations"]}

        async def handler(req):
            context = json.loads(json.loads(req.content)["messages"][-1]["content"])
            await asyncio.sleep(.4)
            sample = by_prompt[context["instruction"]]
            return httpx2.Response(200, json={"model": config.model, "choices": [
                {"message": {"content": json.dumps(envelopes[sample["id"]], ensure_ascii=False)}}]})
        transport = httpx2.MockTransport(handler)

    class BudgetedAdapter(ChatCompletionsLlmAdapter):
        def __init__(self):
            super().__init__(config, transport=transport)
            self.attempts = 0
            self.active = 0

        async def generate_layout_plan(self, user_instruction, current_surface, effective_catalog, **kwargs):
            sid = by_prompt[user_instruction]["id"]
            if self.attempts >= BUDGET:
                log_event(directory / "provider-events.jsonl", {"id": sid, "event": "budget_blocked",
                                                                "at": time.monotonic()})
                raise CompositionError("intent_uncertain", ["Evaluation invocation budget exhausted"])
            self.attempts += 1
            self.active += 1
            log_event(directory / "provider-events.jsonl", {"id": sid, "event": "start",
                       "at": time.monotonic(), "active": self.active, "attempt": self.attempts})
            try:
                return await super().generate_layout_plan(user_instruction, current_surface,
                                                           effective_catalog, **kwargs)
            finally:
                self.active -= 1
                log_event(directory / "provider-events.jsonl", {"id": sid, "event": "finish",
                           "at": time.monotonic(), "active": self.active})

    def observe(payload, metrics, audit):
        sample = by_prompt[payload.prompt]
        record = {"id": sample["id"], "inputMatches": payload.currentSurface == sample["currentSurface"],
                  "metrics": metrics.snapshot(), "provider": vars(audit), "at": time.monotonic()}
        safe_event(directory / "request-metrics.jsonl", record, config.api_key)

    os.environ["A2UI_COMPOSITION_MAX_IN_FLIGHT"] = str(CAPACITY)
    app = create_demo_app(directory / "business.sqlite3", BudgetedAdapter(),
                          catalog_path=directory / "catalog.json", composition_observer=observe,
                          workspace_database_path=directory / "workspace.sqlite3")

    # Capture only evaluation requests through the actual ASGI transport.
    async def capture(scope, receive, send):
        if scope["type"] != "http" or scope["path"] != "/compose":
            return await app(scope, receive, send)
        body, result = bytearray(), bytearray()
        started = time.monotonic()
        status = None

        async def receive_input():
            message = await receive()
            if message["type"] == "http.request":
                body.extend(message.get("body", b""))
            return message

        async def send_output(message):
            nonlocal status
            if message["type"] == "http.response.start":
                status = message["status"]
            elif message["type"] == "http.response.body":
                result.extend(message.get("body", b""))
            await send(message)

        try:
            await app(scope, receive_input, send_output)
        finally:
            try:
                payload = json.loads(body)
                sample = by_prompt[payload["prompt"]]
                response = json.loads(result) if result else None
                safe_event(directory / "http-responses.jsonl", {
                    "id": sample["id"], "prompt": payload["prompt"], "currentSurface": payload["currentSurface"],
                    "httpStatus": status, "body": response, "started": started,
                    "finished": time.monotonic(), "responseSeconds": time.monotonic() - started,
                }, config.api_key)
            except (KeyError, ValueError):
                log_event(directory / "http-responses.jsonl", {"auditBlocked": True, "at": time.monotonic()})

    uvicorn.run(capture, host="127.0.0.1", port=port, access_log=False, log_level="info", lifespan="on")


def indexed(rows):
    found = {}
    for row in rows:
        sid = row.get("id")
        if sid in found:
            raise RuntimeError(f"duplicate observation: {sid}")
        found[sid] = row
    return found


def aggregate(rows):
    admitted = [row for row in rows if row["providerCalls"] > 0]
    allowed = [row for row in admitted if row["category"] in ("layout", "ambiguous_layout")]
    targets = [row for row in admitted if row["surfaceValid"]]
    rejected = [row for row in admitted if row["category"] not in ("layout", "ambiguous_layout")]
    completed = [row for row in rows if "qt" in row]
    def rate(numerator, denominator):
        return {"numerator": numerator, "denominator": denominator,
                "rate": numerator / denominator if denominator else None}
    return {
        "arrivals": len(rows), "modelAdmissions": len(admitted),
        "overloaded": sum(row["httpStatus"] == 429 for row in rows),
        "terminalQt": len(completed), "statusCounts": dict(Counter(str(row["httpStatus"]) for row in rows)),
        "modelPlanValid": rate(sum(row.get("modelPlanValid", False) for row in allowed), len(allowed)),
        "surfaceValid": rate(sum(row["surfaceValid"] for row in allowed), len(allowed)),
        "renderSuccessGivenValidSurface": rate(sum(row["qtApplied"] for row in targets), len(targets)),
        "renderSuccessGivenAllowedAdmission": rate(sum(row["qtApplied"] and row["surfaceValid"] for row in allowed), len(allowed)),
        "oraclePassed": rate(sum(row["oraclePassed"] for row in admitted), len(admitted)),
        "correctRejection": rate(sum(row["oraclePassed"] for row in rejected), len(rejected)),
        "stateProtected": rate(sum(row["stateProtected"] for row in rows), len(rows)),
        "overloadZeroCalls": rate(sum(row["providerCalls"] == 0 and row["stateProtected"]
                                      for row in rows if row["httpStatus"] == 429),
                                  sum(row["httpStatus"] == 429 for row in rows)),
        "errorCodes": dict(Counter(row["errorCode"] for row in rows if row["errorCode"])),
        "latencySeconds": {
            "provider": latency([row["providerSeconds"] for row in admitted if row["providerSeconds"] is not None]),
            "httpAccepted": latency([row["responseSeconds"] for row in admitted if row["responseSeconds"] is not None]),
            "qtEndToEndAccepted": latency([row["qt"]["endToEndSeconds"] for row in admitted if "qt" in row]),
            "qtEndToEndApplied": latency([row["qt"]["endToEndSeconds"] for row in admitted if row["qtApplied"]]),
            "overloadQt": latency([row["qt"]["endToEndSeconds"] for row in completed if row["httpStatus"] == 429]),
            "renderer": latency([row["qt"]["rendererSeconds"] for row in completed if row["qt"]["rendererCalls"]]),
            "parser": latency([row["stageSeconds"]["layoutPlanParser"] for row in admitted
                               if row.get("calls", {}).get("layoutPlanParser")]),
            "compiler": latency([row["stageSeconds"]["compiler"] for row in admitted
                                 if row.get("calls", {}).get("compiler")]),
        },
    }


def build_report(plan, directory, config, offline, qt_returncode):
    calls = Counter(event["id"] for event in read_events(directory / "provider-events.jsonl")
                    if event["event"] == "start")
    observation = indexed(read_events(directory / "request-metrics.jsonl"))
    http = indexed(read_events(directory / "http-responses.jsonl"))
    qt_path = directory / "qt-results.json"
    qt = indexed(json.loads(qt_path.read_text())) if qt_path.is_file() else {}
    catalog = json.loads((directory / "catalog.json").read_text())
    rows = []
    for wave in plan:
        for sample in wave["samples"]:
            sid = sample["id"]
            record = observation.get(sid, {})
            http_result = http.get(sid, {})
            qt_result = qt.get(sid)
            if qt_result and sensitive_report_reason(qt_result, config.api_key):
                qt_result = None
            metrics = record.get("metrics", {})
            body = http_result.get("body") or {}
            surface = body.get("surface")
            error = body.get("error", {})
            surface_valid = surface is not None and not validate_surface_spec(surface, catalog=catalog)
            row = {"id": sid, "wave": wave["id"], "concurrency": wave["concurrency"],
                   "category": sample["category"], "providerCalls": calls[sid],
                   "httpStatus": http_result.get("httpStatus"), "errorCode": error.get("code"),
                   "reason": error.get("reason"), "errorStage": error.get("stage"),
                   "retryable": error.get("retryable"), "noticeCode": body.get("notice", {}).get("code"),
                   "responseSeconds": http_result.get("responseSeconds"), "surfaceProduced": surface is not None,
                   "surfaceValid": surface_valid, "semanticMatch": intent.semantic_match(
                       sample, sample["currentSurface"], surface) if surface_valid and sample["category"] == "layout" else None,
                   "semanticNoop": surface_valid and _surface_signature(sample["currentSurface"]) == _surface_signature(surface),
                   "providerSeconds": record.get("provider", {}).get("seconds"),
                   "inputMatches": record.get("inputMatches", False),
                   **metrics, "qtApplied": bool(qt_result and qt_result["applied"]), "oraclePassed": False,
                   "stateProtected": False}
            if qt_result:
                row["qt"] = qt_result
                row["stateProtected"] = all(qt_result.get(field, False) for field in
                    ("businessStatePreserved", "themePreserved", "buttonsRestored", "diagnosticShown")) and (
                        qt_result["surface"] == surface if qt_result["applied"] else qt_result["pagePreserved"])
                if metrics and calls[sid] == 1 and row["inputMatches"]:
                    row["oraclePassed"] = judge_intent(sample, row, qt_result) and row["stateProtected"]
            rows.append(row)
    groups = {str(n): aggregate([row for row in rows if row["concurrency"] == n]) for n in (1, 2, 4, 8)}
    for group in plan:
        wave = [row for row in rows if row["wave"] == group["id"]]
        seconds = max((row["qt"]["waveSeconds"] for row in wave if "qt" in row), default=None)
        group["summary"] = aggregate(wave)
        group["summary"]["waveSeconds"] = seconds
        group["summary"]["admittedThroughputPerSecond"] = group["summary"]["modelAdmissions"] / seconds if seconds else None
    resource = read_events(directory / "resources.jsonl")
    provider = read_events(directory / "provider-events.jsonl")
    business = read_events(directory / "business-probes.jsonl")
    return {"mode": "historical-envelope-smoke" if offline else "real-provider-live-qt",
            "realProviderRequests": 0 if offline else sum(calls.values()), "providerAttemptBudget": BUDGET,
            "peakLocalProviderCalls": max((event.get("active", 0) for event in provider), default=0),
            "budgetBlocked": sum(event["event"] == "budget_blocked" for event in provider),
            "qtProcessExitCode": qt_returncode, "overall": aggregate(rows), "byConcurrency": groups,
            "byWave": [{"id": g["id"], "concurrency": g["concurrency"], **g["summary"]} for g in plan],
            "resourcePeaks": {"threads": max((r["threads"] for r in resource), default=0),
                              "rssKiB": max((r["rssKiB"] for r in resource), default=0),
                              "sockets": max((r["sockets"] for r in resource), default=0)},
            "businessProbes": {path: {"results": dict(Counter(str(r["status"]) for r in business if r["path"] == path)),
                                      "seconds": latency([r["seconds"] for r in business if r["path"] == path])}
                               for path in sorted({r["path"] for r in business})},
            "observations": rows}


def run(args):
    if not args.offline and (not args.confirm_real_provider or args.max_real_requests != BUDGET):
        raise SystemExit("Real evaluation requires --confirm-real-provider --max-real-requests 32")
    config = (LlmConfig("http://local-simulation.test/chat", "historic-envelope-simulation", "test-key", 5)
              if args.offline else config_from_environment())
    if config is None:
        raise SystemExit("Provider configuration unavailable")
    plan = request_plan()
    if args.offline:
        # One wave at each concurrency is sufficient before committing real calls.
        plan = [plan[0], plan[2], plan[5], plan[9]]
    if sensitive_report_reason(plan, config.api_key):
        raise SystemExit("Evaluation inputs contain sensitive content")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    flags = ["--offline"] if args.offline else []
    with tempfile.TemporaryDirectory(prefix="a2ui-live-concurrency-") as temp:
        directory = Path(temp)
        # Qt runs in a Docker container as root; only non-sensitive fixtures/results are mounted.
        directory.chmod(0o755)
        catalog = assets(intent.read_json(ROOT / "shared/catalog/profiles/legacy.json"))
        from backend.agent_service.component_catalog import json_bytes
        (directory / "catalog.json").write_bytes(json_bytes(catalog["catalog/component-catalog.json"]))
        write_json(directory / "plan.json", plan)
        port = free_port()
        base = f"http://127.0.0.1:{port}"
        endpoint = urlsplit(config.endpoint)
        write_json(output / "environment.json", {
            "mode": "offline" if args.offline else "real", "profile": "legacy",
            "model": config.model, "providerHost": endpoint.hostname,
            "providerTimeoutSeconds": config.timeout_seconds, "capacity": CAPACITY,
            "corpusSha256": hashlib.sha256(intent.CORPUS_PATH.read_bytes()).hexdigest(),
            "catalogSha256": hashlib.sha256((directory / "catalog.json").read_bytes()).hexdigest(),
            "gitHead": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT).decode().strip(),
            "providerAttemptBudget": BUDGET, "python": sys.version, "cpuCount": os.cpu_count(),
            "command": [sys.executable, *sys.argv]})
        write_json(output / "plan.json", plan)
        stop = threading.Event()
        probes = []
        returncode = None
        backend_log = (directory / "backend.log").open("w")
        backend = subprocess.Popen([sys.executable, __file__, "--child", str(port), str(directory), *flags],
                                   cwd=ROOT, stdout=backend_log, stderr=backend_log)
        try:
            for _ in range(100):
                health = request(base, "/health")
                if health["status"] == 200:
                    break
                if backend.poll() is not None:
                    raise RuntimeError("Backend startup failed")
                time.sleep(.1)
            else:
                raise RuntimeError("Backend startup timeout")
            digest = hashlib.sha256((directory / "catalog.json").read_bytes()).hexdigest()
            assert health["body"]["catalogSha256"] == digest
            def business_probe():
                while not stop.is_set():
                    for path in ("/health", "/api/calculations/summary"):
                        row = request(base, path)
                        log_event(directory / "business-probes.jsonl", row)
                    stop.wait(.25)
            probes = [threading.Thread(target=business_probe),
                      threading.Thread(target=sample_resources, args=(backend.pid, stop, directory / "resources.jsonl"))]
            for probe in probes:
                probe.start()
            environment = dict(os.environ, A2UI_LIVE_COMPOSITION_INPUT=str(directory / "plan.json"),
                A2UI_LIVE_COMPOSITION_OUTPUT=str(directory / "qt-results.json"),
                A2UI_LIVE_COMPOSITION_URL=base, A2UI_CATALOG_PATH=str(directory / "catalog.json"),
                A2UI_LIVE_COMPOSITION_TIMEOUT_MS=str(math.ceil(config.timeout_seconds * 1000) + 30000),
                QT_QPA_PLATFORM="offscreen")
            # The command carries only paths and local endpoint, no Provider credentials.
            with (directory / "qt.log").open("w") as stream:
                process = subprocess.Popen(shlex.split(args.qt_command), env=environment, cwd=ROOT,
                                           stdout=stream, stderr=stream)
                periodic = time.monotonic()
                while process.poll() is None:
                    time.sleep(.5)
                    if time.monotonic() - periodic > 10:
                        events = read_events(directory / "provider-events.jsonl")
                        print("provider attempts", sum(e["event"] == "start" for e in events),
                              "completed", sum(e["event"] == "finish" for e in events), flush=True)
                        periodic = time.monotonic()
                returncode = process.returncode
        finally:
            stop.set()
            for probe in probes:
                probe.join()
            backend.terminate()
            backend.wait(timeout=30)
            backend_log.close()
            report = build_report(plan, directory, config, args.offline, returncode)
            if sensitive_report_reason(report, config.api_key):
                raise RuntimeError("Report contains sensitive content")
            write_json(output / "report.json", report)
            for path in directory.iterdir():
                if path.suffix not in (".json", ".jsonl", ".log") or path.name == "plan.json":
                    continue
                text = path.read_text(encoding="utf-8", errors="replace")
                if config.api_key not in text and not sensitive_report_reason(text, config.api_key):
                    (output / path.name).write_text(text)
            print(json.dumps({k: v for k, v in report.items() if k not in ("observations", "byWave")},
                             ensure_ascii=False, indent=2), flush=True)
    return 0 if returncode == 0 else 1


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "--child":
        child(int(sys.argv[2]), Path(sys.argv[3]), "--offline" in sys.argv[4:])
    else:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument("--output", type=Path, required=True)
        parser.add_argument("--qt-command", required=True)
        parser.add_argument("--offline", action="store_true")
        parser.add_argument("--confirm-real-provider", action="store_true")
        parser.add_argument("--max-real-requests", type=int, default=0)
        raise SystemExit(run(parser.parse_args()))
