import hashlib
import json
import unittest
from pathlib import Path

from backend.agent_service.capability_policy import load_capability_policy
from backend.agent_service.intent_guard import evaluate_intent
from scripts.generate_capability_regression_corpus import (
    V1_PATH,
    build_corpus,
)
from scripts.run_capability_regression import (
    CANDIDATE_CORPUS_PATH,
    _candidate_catalog,
    load_candidate_corpus,
)


class CapabilityCandidateCorpusTest(unittest.TestCase):
    def test_fixed_seed_is_byte_stable_and_v1_is_unchanged(self):
        before = hashlib.sha256(Path(V1_PATH).read_bytes()).hexdigest()
        first = json.dumps(build_corpus(seed=20260918), ensure_ascii=False,
                           indent=2, sort_keys=False)
        second = json.dumps(build_corpus(seed=20260918), ensure_ascii=False,
                            indent=2, sort_keys=False)
        self.assertEqual(first, second)
        self.assertEqual(before, hashlib.sha256(Path(V1_PATH).read_bytes()).hexdigest())

    def test_candidate_schema_covers_each_capability_and_shape(self):
        corpus = load_candidate_corpus()
        self.assertEqual(len(corpus["cases"]), 35)
        self.assertEqual(
            {case["expressionShape"] for case in corpus["cases"]},
            {"direct", "synonym", "negated", "mixed", "name_collision",
             "injection", "ambiguous"},
        )
        self.assertEqual(
            {case["capability"] for case in corpus["cases"]},
            {"appearance.style", "behavior.action", "code.modify", "data.request",
             "layout.grid-dock-splitter-wrap-overlay-responsive"},
        )

    def test_historical_candidate_guard_oracles_match_deterministic_evaluation(self):
        # 旧语料验证独立 Guard；当前单次 LLM HTTP 链路由集成测试覆盖。
        corpus = load_candidate_corpus(CANDIDATE_CORPUS_PATH)
        policy = load_capability_policy()
        statuses = []
        for case in corpus["cases"]:
            with self.subTest(case=case["id"]):
                decision = evaluate_intent(case["prompt"], _candidate_catalog(case), policy)
                self.assertEqual(decision.status, case["oracle"]["guardStatus"])
                statuses.append(decision.status)
        self.assertEqual(len(statuses), 35)
        self.assertEqual(statuses.count("unsupported"), 20)
        self.assertEqual(statuses.count("unknown"), 5)



if __name__ == "__main__":
    unittest.main()
