import copy
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

try:
    from fastapi.testclient import TestClient
except ImportError:
    TestClient = None

from scripts.run_composition_regression import (
    FAKE_CONFIG, load_corpus, prepare_real_replay, run_offline, summarize,
)
from scripts.run_llm_acceptance import sensitive_report_reason


class CompositionRegressionRunnerTest(unittest.TestCase):
    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_full_corpus_uses_fixed_denominators_and_one_llm_per_request(self):
        corpus, rows = run_offline()
        counts = summarize(corpus["cases"], rows)["all"]
        self.assertEqual(counts["denominator"], 24)
        self.assertEqual(counts["passed"], 24)
        self.assertEqual(counts["calls"], {"llm": 24, "layoutPlanParser": 9, "compiler": 8, "renderer": 0})
        self.assertEqual(counts["falseRejection"], 0)
        self.assertEqual(counts["downstreamZeroCalls"], counts["rejectDenominator"])
        self.assertEqual(counts["semanticNoop"], 0)
        self.assertEqual(counts["unexpectedIntentUncertain"], 0)
        self.assertEqual(counts["intentUncertain"], 5)
        timeout = next(row for row in rows if row["id"] == "UC-022")
        self.assertEqual(timeout["firstFailureStage"], "llm")
        self.assertEqual(timeout["calls"], {"llm": 1, "layoutPlanParser": 0, "compiler": 0, "renderer": 0})

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_existing_pb_048_regression_runs_current_contract(self):
        corpus, rows = run_offline(source_sample="PB-048")
        self.assertEqual(len(rows), 1)
        self.assertTrue(rows[0]["passed"])
        self.assertEqual(rows[0]["calls"], {"llm": 1, "layoutPlanParser": 0, "compiler": 0, "renderer": 0})
        self.assertEqual(corpus["cases"][0]["sourceSampleId"], "PB-048")

    def test_real_gate_never_calls_model_without_all_conditions(self):
        corpus = load_corpus()
        with patch("scripts.run_composition_regression._run_case") as run_case:
            with patch("scripts.run_composition_regression.config_from_environment", return_value=None):
                for confirmed, budget in ((False, 24), (True, 1), (True, 24)):
                    result = prepare_real_replay(corpus, confirmed, budget)
                    self.assertEqual(result["status"], "not_executed")
                    self.assertEqual(result["fixedDenominator"], 17)
                    self.assertEqual(result["completedSamples"], 0)
                    self.assertFalse(result["gatePassed"])
            run_case.assert_not_called()

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_real_gate_checks_sensitive_input_and_performs_only_eligible_cases(self):
        corpus, rows = run_offline()
        by_id = {row["id"]: row for row in rows}
        with TemporaryDirectory() as directory:
            path = Path(directory) / "provider.local.env"
            path.write_text("A2UI_LLM_ENDPOINT={}\nA2UI_LLM_MODEL={}\n"
                            "A2UI_LLM_API_KEY={}\nA2UI_LLM_TIMEOUT_SECONDS={}\n".format(
                                *FAKE_CONFIG), encoding="utf-8")
            path.chmod(0o600)
            with patch.dict(os.environ, {"A2UI_PROVIDER_CONFIG": str(path)}, clear=True), patch(
                "scripts.run_composition_regression._run_case"
            ) as run_case:
                unsafe = copy.deepcopy(corpus)
                unsafe["cases"][0]["prompt"] = "Bearer abcdefghijklmnop"
                self.assertEqual(prepare_real_replay(unsafe, True, 17)["status"], "not_executed")
                run_case.assert_not_called()
                run_case.side_effect = lambda case, config, offline: by_id[case["id"]]
                result = prepare_real_replay(corpus, True, 17)
                self.assertEqual(result["status"], "complete")
                self.assertEqual(result["completedSamples"], 17)
                self.assertTrue(result["gatePassed"])
                self.assertEqual(run_case.call_count, 17)
                self.assertTrue(all(call[0][1] == FAKE_CONFIG and not call[0][2]
                                    for call in run_case.call_args_list))
        self.assertIsNotNone(sensitive_report_reason({"raw": "Authorization: hidden"}, FAKE_CONFIG.api_key))

    def test_incomplete_group_preserves_fixed_denominator(self):
        corpus = load_corpus()
        cases = [case for case in corpus["cases"] if case.get("sourceSampleId") == "PB-048"]
        counts = summarize(cases, [])["all"]
        self.assertEqual(counts["denominator"], 1)
        self.assertEqual(counts["completed"], 0)
        self.assertEqual(counts["downstreamZeroCalls"], 0)


if __name__ == "__main__":
    unittest.main()
