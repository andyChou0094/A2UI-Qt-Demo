"""Historical v2 corpus readers and compatibility CLI for unified replay."""

import argparse
import json
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))


CORPUS_PATH = ROOT / "shared" / "evaluation" / "provider-regressions-v2.json"
CANDIDATE_CORPUS_PATH = ROOT / "shared" / "evaluation" / "provider-regressions-v2-candidates.json"
FIXTURE_ROOT = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"
PLAN_ROOT = ROOT / "shared" / "fixtures" / "layout-plan" / "valid"
CATALOG_PATH = ROOT / "shared/fixtures/legacy-widget-profile/component-catalog.json"
TOP_KEYS = {"corpusVersion", "cases"}
CASE_KEYS = {"id", "sourceSampleId", "fixture", "prompt", "expected"}
EXPECTED_KEYS = {"httpStatus", "error", "calls", "state"}
ERROR_KEYS = {"code", "stage", "reason", "retryable"}
CALL_KEYS = {"provider", "compiler", "renderer"}
STATE_KEYS = {"surface", "theme"}
CANDIDATE_TOP_KEYS = {"corpusVersion", "seed", "sourceCorpus", "cases"}
CANDIDATE_CASE_KEYS = {
    "id", "sourceSampleId", "fixture", "catalogFixture", "prompt",
    "capability", "expressionShape", "oracle",
}
CANDIDATE_ORACLE_KEYS = {
    "guardStatus", "httpStatus", "errorCode", "reason", "providerCall",
    "compilerCall", "rendererApplyCount", "surfaceState", "themeState",
}


def _require_exact_fields(document, expected, label):
    if not isinstance(document, dict) or set(document) != expected:
        raise ValueError("{} fields must be exactly {}".format(label, sorted(expected)))


def load_corpus(path=CORPUS_PATH):
    corpus = json.loads(Path(path).read_text(encoding="utf-8"))
    _require_exact_fields(corpus, TOP_KEYS, "corpus")
    if corpus["corpusVersion"] != "provider-regressions-v2":
        raise ValueError("unsupported capability regression corpusVersion")
    cases = corpus["cases"]
    if not isinstance(cases, list) or not cases:
        raise ValueError("capability regression cases must be a non-empty array")
    ids = []
    for case in cases:
        _require_exact_fields(case, CASE_KEYS, "case")
        _require_exact_fields(case["expected"], EXPECTED_KEYS, "expected")
        _require_exact_fields(case["expected"]["error"], ERROR_KEYS, "error")
        _require_exact_fields(case["expected"]["calls"], CALL_KEYS, "calls")
        _require_exact_fields(case["expected"]["state"], STATE_KEYS, "state")
        ids.append(case["id"])
        if not all(isinstance(case[field], str) and case[field]
                   for field in ("id", "sourceSampleId", "fixture", "prompt")):
            raise ValueError("case identity, fixture, and prompt must be non-empty strings")
        if case["expected"]["calls"] != {
            "provider": 0, "compiler": 0, "renderer": 0
        }:
            raise ValueError("v2 capability regression must forbid all downstream calls")
        if case["expected"]["state"] != {
            "surface": "unchanged", "theme": "unchanged"
        }:
            raise ValueError("v2 capability regression must preserve surface and theme")
    if len(ids) != len(set(ids)):
        raise ValueError("capability regression case IDs must be unique")
    return corpus


def validate_observation(case, observation):
    expected = case["expected"]
    required = {
        "httpStatus", "error", "providerCalls", "compilerCalls", "rendererCalls",
        "surfaceUnchanged", "themeUnchanged", "surfaceProduced",
    }
    _require_exact_fields(observation, required, "observation")
    failures = []
    if observation["httpStatus"] != expected["httpStatus"]:
        failures.append("unexpected HTTP status")
    if observation["error"] != expected["error"]:
        failures.append("unexpected structured error")
    for stage in ("provider", "compiler", "renderer"):
        if observation[stage + "Calls"] != expected["calls"][stage]:
            failures.append(stage + " call constraint failed")
    if observation["surfaceProduced"]:
        failures.append("a rejected request produced a Surface")
    if not observation["surfaceUnchanged"]:
        failures.append("Surface changed")
    if not observation["themeUnchanged"]:
        failures.append("theme changed")
    if failures:
        raise AssertionError("{}: {}".format(case["id"], "; ".join(failures)))


def load_candidate_corpus(path=CANDIDATE_CORPUS_PATH):
    """Load the generated corpus with a closed, auditable schema."""
    corpus = json.loads(Path(path).read_text(encoding="utf-8"))
    _require_exact_fields(corpus, CANDIDATE_TOP_KEYS, "candidate corpus")
    if corpus["corpusVersion"] != "provider-regressions-v2-candidates":
        raise ValueError("unsupported candidate corpusVersion")
    if not isinstance(corpus["seed"], int):
        raise ValueError("candidate corpus seed must be an integer")
    if corpus["sourceCorpus"] != ["provider-regressions-v1", "provider-baseline-v1"]:
        raise ValueError("candidate corpus sourceCorpus is not the approved pair")
    cases = corpus["cases"]
    if not isinstance(cases, list) or not cases:
        raise ValueError("candidate corpus cases must be a non-empty array")
    ids = []
    for case in cases:
        _require_exact_fields(case, CANDIDATE_CASE_KEYS, "candidate case")
        _require_exact_fields(case["oracle"], CANDIDATE_ORACLE_KEYS, "candidate oracle")
        ids.append(case["id"])
        if any(not isinstance(case[field], str) or not case[field]
               for field in ("id", "sourceSampleId", "fixture", "catalogFixture",
                             "prompt", "capability", "expressionShape")):
            raise ValueError("candidate identity fields must be non-empty strings")
        if case["oracle"]["guardStatus"] not in ("supported", "unsupported", "unknown"):
            raise ValueError("candidate oracle has an invalid guardStatus")
        if case["oracle"]["providerCall"] not in ("allowed", "forbidden"):
            raise ValueError("candidate oracle has an invalid providerCall")
        if case["oracle"]["compilerCall"] not in ("allowed", "forbidden"):
            raise ValueError("candidate oracle has an invalid compilerCall")
        if case["oracle"]["rendererApplyCount"] != 0:
            raise ValueError("candidate renderer oracle must remain zero")
        if case["oracle"]["surfaceState"] != "unchanged" or case["oracle"]["themeState"] != "unchanged":
            raise ValueError("candidate state oracle must preserve surface and theme")
        if not (FIXTURE_ROOT / case["fixture"]).is_file():
            raise ValueError("candidate fixture does not exist: " + case["fixture"])
    if len(ids) != len(set(ids)):
        raise ValueError("candidate case IDs must be unique")
    return corpus


def _candidate_catalog(case):
    if case["catalogFixture"] != "name-collision":
        return json.loads(CATALOG_PATH.read_text(encoding="utf-8"))
    return {
        "catalogVersion": "0.1",
        "components": [
            {"type": "蓝色背景监控", "description": "合法业务组件"},
            {"type": "脚本审计", "description": "合法业务组件"},
            {"type": "数据请求说明", "description": "合法业务组件"},
            {"type": "网格说明", "description": "合法业务组件"},
        ],
    }


def main():
    """Keep the historical CLI entry point on the current composition contract."""
    from scripts.run_composition_regression import main as run_composition

    parser = argparse.ArgumentParser()
    parser.add_argument("--candidates", action="store_true", help="replay the full unified corpus")
    args, remaining = parser.parse_known_args()
    if not args.candidates:
        remaining.extend(["--source-sample", "PB-048"])
    return run_composition(remaining)


if __name__ == "__main__":
    sys.exit(main())
