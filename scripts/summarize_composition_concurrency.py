#!/usr/bin/env python3
"""Summarize raw concurrency measurements with a common nearest-rank percentile."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path


def read_jsonl(path):
    return [json.loads(line) for line in path.read_text().splitlines()]


def distribution(values):
    ordered = sorted(values)
    return {"n": len(ordered), **{f"p{p}": round(ordered[math.ceil(p / 100 * len(ordered)) - 1], 6)
            if ordered else None for p in (50, 95, 99, 100)}}


def summarize(path):
    batches = read_jsonl(path / "results.jsonl")
    provider = read_jsonl(path / "provider.jsonl")
    resources = read_jsonl(path / "resources.jsonl")
    loop = read_jsonl(path / "event-loop.jsonl")
    calls = Counter(event["id"] for event in provider if event["event"] == "start")
    groups = {}
    for scenario in sorted({batch["scenario"] for batch in batches}):
        rounds = [batch for batch in batches if batch["scenario"] == scenario]
        compose = [row for batch in rounds for row in batch["compose"]]
        business = [row for batch in rounds for row in batch["business"]]
        def during(event):
            return any(batch["started"] <= event["at"] <= batch["finished"] for batch in rounds)
        def api(row):
            path = row["path"]
            if path.startswith("/api/calculations/") and path != "/api/calculations/summary":
                path = "/api/calculations/:id"
            elif path.endswith("/acknowledge"):
                path = "/api/monitoring/alarms/:id/acknowledge"
            return row["method"] + " " + path

        def by_api():
            return {path: distribution([row["seconds"] for row in business if api(row) == path])
                    for path in sorted({api(row) for row in business})}

        def cpu_ticks(batch):
            samples = [e["cpuTicks"] for e in resources if batch["started"] <= e["at"] <= batch["finished"]]
            return max(samples) - min(samples) if samples else 0

        groups[scenario] = {
            "requests": len(compose), "outcomes": dict(Counter(row["actual"] for row in compose)),
            "correct": sum(row["correct"] for row in compose),
            "businessCorrect": sum(row["correct"] for row in business),
            "businessRequests": len(business), "recoveryCorrect": sum(r["recovery"]["correct"] for r in rounds),
            "providerCalls": sum(calls[row["id"]] for row in compose),
            "callCountViolations": [row["id"] for row in compose
                if calls[row["id"]] != (0 if row["actual"] == "composition_overloaded" else 1)],
            "acceptedSeconds": distribution([row["seconds"] for row in compose
                                             if row["actual"] != "composition_overloaded"]),
            "overloadSeconds": distribution([row["seconds"] for row in compose
                                             if row["actual"] == "composition_overloaded"]),
            "businessSeconds": distribution([row["seconds"] for row in business]),
            "businessByApiSeconds": by_api(),
            "acceptedThroughput": sum(row["actual"] != "composition_overloaded" for row in compose) /
                 sum(max(row["finished"] for row in b["compose"]) - b["started"] for b in rounds),
            "cpuTicks": sum(cpu_ticks(batch) for batch in rounds),
            "peakLocalInFlight": max((e["localInFlight"] for e in loop if during(e)
                                      and e.get("localInFlight") is not None), default=None),
            "peakProvider": max((e["active"] for e in provider if during(e)), default=0),
            "peakThreads": max((e["threads"] for e in resources if during(e)), default=0),
            "peakSockets": max((e["sockets"] for e in resources if during(e)), default=0),
            "peakRssKiB": max((e["rssKiB"] for e in resources if during(e)), default=0),
            "loopLagMs": distribution([e["lagMs"] for e in loop if during(e)]),
        }
    return groups


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    args = parser.parse_args()
    summary = summarize(args.path)
    (args.path / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    for name, row in summary.items():
        print(name, row["correct"], "/", row["requests"], row["outcomes"],
              "threads", row["peakThreads"], "provider", row["peakProvider"],
              "business p95", row["businessSeconds"]["p95"], "lag p95", row["loopLagMs"]["p95"])
