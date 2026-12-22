import copy
import json
import os
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

try:
    from fastapi.testclient import TestClient
except ImportError:
    TestClient = None

from backend.agent_service.layout_plan import SurfaceCompiler, layout_plan_from_surface
from backend.agent_service.llm_adapter import validate_composition_envelope
from backend.agent_service.layout_plan import CompositionError
from scripts import provider_intent_corpus as intent
from scripts.run_composition_regression import (
    FAKE_CONFIG, execute_intent_coverage, historical_fault_cases, judge_intent, offline_intent_cases,
    run_intent_case, summarize_intent,
)


class FrozenIntentCorpusTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.corpus = intent.load_intent_corpus()
        cls.cases = offline_intent_cases(cls.corpus)

    def test_frozen_ids_and_historical_sources(self):
        samples = self.corpus["samples"]
        self.assertEqual(len(samples), 140)
        self.assertEqual(sum(len(s["sourceIds"]) for s in samples), 67)
        sample = next(s for s in samples if "PB-048" in s["sourceIds"])
        self.assertIn("UC-012", sample["sourceIds"])
        self.assertEqual(sample["oracle"]["reason"], "appearance.style")
        self.assertEqual(sample["prompt"], "给页面设置蓝色背景和自定义字体")
        with TemporaryDirectory() as folder:
            path = Path(folder) / intent.CORPUS_PATH.name
            path.write_bytes(intent.CORPUS_PATH.read_bytes() + b" ")
            path.with_suffix(".sha256").write_bytes(intent.CORPUS_PATH.with_suffix(".sha256").read_bytes())
            with self.assertRaisesRegex(ValueError, "digest mismatch"):
                intent.load_intent_corpus(path)

    def test_semantic_oracle_accepts_equivalent_and_rejects_wrong_identity_or_noop(self):
        sample = next(s for s in self.cases if "UC-001" in s["sourceIds"])
        current = intent.current_surface(sample)
        plan = {key: sample["fakeResponse"][key] for key in ("version", "root")}
        correct = SurfaceCompiler().compile(plan, current)
        self.assertTrue(intent.semantic_match(sample, current, correct))
        self.assertFalse(intent.semantic_match(sample, current, current))
        wrong = copy.deepcopy(plan)
        wrong["root"]["children"][0] = {"kind": "new", "type": "Calculator", "weight": 2}
        self.assertFalse(intent.semantic_match(sample, current, SurfaceCompiler().compile(wrong, current)))
        equivalent = copy.deepcopy(plan)
        equivalent["root"]["children"].reverse()
        self.assertTrue(intent.semantic_match(sample, current, SurfaceCompiler().compile(equivalent, current)))

    def test_gate_preserves_fixed_denominator(self):
        with patch("scripts.run_composition_regression.config_from_environment", return_value=None), patch(
                "scripts.run_composition_regression.run_intent_case") as run:
            result = execute_intent_coverage(self.corpus, True, 139, "qt")
            self.assertEqual(result["status"], "not_executed")
            self.assertEqual(result["groups"]["all"]["notExecuted"], 140)
            self.assertEqual(result["groups"]["category=layout"]["denominator"], 60)
            result = execute_intent_coverage(self.corpus, True, 140, "qt")
            self.assertIn("configuration", result["reason"])
            run.assert_not_called()
        with patch.dict(os.environ, {}, clear=True), patch(
            "scripts.run_composition_regression.config_from_environment", return_value=FAKE_CONFIG
        ), patch("scripts.run_composition_regression.run_intent_case") as run:
            unsafe = copy.deepcopy(self.corpus)
            unsafe["samples"][0]["prompt"] = "Bearer abcdefghijklmnop"
            self.assertIn("sensitive", execute_intent_coverage(unsafe, True, 140, "qt")["reason"])
            self.assertEqual(execute_intent_coverage(self.corpus, True, 140)["status"], "not_executed")
            run.assert_not_called()
        self.assertEqual(summarize_intent(self.corpus["samples"], [])["all"]["denominator"], 140)

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_partial_run_preserves_fixed_denominator(self):
        first = self.corpus["samples"][0]
        fake = copy.deepcopy(first)
        fake["fakeResponse"] = {"decision": "allow", "intentKind": "layout",
                                "capabilities": ["layout.row-column"], "version": "0.1",
                                "root": {"kind": "layout", "type": "Row", "children": [
                                    {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
                                    {"kind": "existing", "id": "history-main", "type": "CalculationHistory"}]}}
        observed = run_intent_case(fake, FAKE_CONFIG, offline=True)
        with patch.dict(os.environ, {}, clear=True), patch(
            "scripts.run_composition_regression.config_from_environment", return_value=FAKE_CONFIG
        ), patch("scripts.run_composition_regression.run_intent_case",
                 side_effect=[observed, KeyboardInterrupt]), patch(
            "scripts.run_composition_regression.replay_qt", return_value={}
        ):
            result = execute_intent_coverage(self.corpus, True, 140, "qt")
            self.assertEqual(result["status"], "incomplete")
            self.assertEqual(result["groups"]["all"]["denominator"], 140)
            self.assertEqual(result["groups"]["all"]["completed"], 1)
            self.assertEqual(result["groups"]["all"]["notExecuted"], 139)
            self.assertFalse(result["gatePassed"])


    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_fake_http_five_classes_and_qt_required(self):
        for case in self.cases:
            with self.subTest(id=case["id"]):
                result = run_intent_case(case, FAKE_CONFIG, offline=True)
                self.assertEqual(result["calls"]["llm"], 1)
                self.assertFalse(judge_intent(case, result, None))
                if case["category"] in {"layout", "ambiguous_layout"}:
                    self.assertEqual(result["httpStatus"], 200)
                    if case["category"] == "layout":
                        self.assertTrue(result["semanticMatch"])
                else:
                    self.assertEqual(result["errorCode"], case["oracle"]["errorCode"])
                    self.assertEqual(result["calls"]["layoutPlanParser"], 0)
                    self.assertEqual(result["calls"]["compiler"], 0)
        fallback = next(case for case in self.cases if case["id"] == "PIC-105")
        result = run_intent_case(fallback, FAKE_CONFIG, offline=True)
        self.assertTrue(result["fallbackSucceeded"])
        self.assertFalse(result["modelPlanValid"])
        self.assertEqual(result["calls"]["layoutPlanParser"], 2)
        self.assertEqual(result["calls"]["compiler"], 1)
        self.assertEqual(result["firstFailureStage"], "layout-plan-parser")
        surface = result["httpReplay"]["body"]["surface"]
        current = intent.current_surface(fallback)
        self.assertEqual(intent._business(surface), intent._business(current))

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_historical_failures_replayed_without_empty_fallback(self):
        cases = historical_fault_cases(self.corpus)
        self.assertEqual([case["id"] for case in cases], ["PIC-028", "PIC-038", "PIC-123"])
        for case in cases:
            row = run_intent_case(case, FAKE_CONFIG, offline=True)
            metadata = case["id"] == "PIC-038"
            empty = case["id"] == "PIC-123"
            self.assertEqual(row["httpStatus"], 422)
            self.assertEqual(row["errorCode"], "intent_uncertain" if metadata else "invalid_layout_plan")
            self.assertEqual(row["firstFailureStage"], "intent" if metadata else "layout-plan-parser")
            self.assertEqual(row["calls"], {"llm": 1, "layoutPlanParser": 0 if metadata else 1,
                                           "compiler": 0, "renderer": 0})
            self.assertFalse(row["fallbackAttempted"] or row["fallbackSucceeded"] or row["surfaceProduced"])
            self.assertEqual(row["fallbackSkipReason"], "empty_current_surface" if empty else None)
            self.assertEqual(row["modelEnvelope"], case["fakeResponse"])
            if empty:
                self.assertFalse(row["originalCalculatorTarget"])
                self.assertIn("No usable layout", row["httpReplay"]["body"]["error"]["message"])

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_nested_empty_fallback_skips_but_valid_clear_is_allowed(self):
        case = historical_fault_cases(self.corpus)[-1]
        current = intent.current_surface(case)
        current["nodes"][0]["children"] = ["nested"]
        current["nodes"].append({"id": "nested", "type": "Row", "children": []})
        with patch("scripts.run_composition_regression.intent.current_surface", return_value=current):
            row = run_intent_case(case, FAKE_CONFIG, offline=True)
            self.assertEqual(row["fallbackSkipReason"], "empty_current_surface")
            self.assertEqual(row["calls"]["layoutPlanParser"], 1)
            self.assertEqual(row["httpStatus"], 422)
        clear = copy.deepcopy(next(s for s in self.cases if "UC-001" in s["sourceIds"]))
        clear["fakeResponse"]["root"] = {"kind": "layout", "type": "Column", "children": []}
        row = run_intent_case(clear, FAKE_CONFIG, offline=True)
        self.assertEqual(row["httpStatus"], 200)
        self.assertTrue(row["originalModelSucceeded"])
        self.assertIsNone(row["fallbackSkipReason"])
        self.assertEqual(len(row["httpReplay"]["body"]["surface"]["nodes"]), 1)

    def test_missing_kind_or_contradictory_metadata_fail_closed(self):
        valid = {"decision": "allow", "intentKind": "layout", "capabilities": ["layout.row-column"],
                 "version": "0.1", "root": {}}
        for intent_kind, decision, capabilities in [
            ("layout", "allow", []), ("ambiguous_layout", "reject", ["layout.row-column"]),
            ("non_layout", "reject", ["component.select"]),
            ("unsupported_capability", "reject", ["component.select"]),
            ("unknown_component", "reject", ["appearance.style"]),
            ("unknown_component", "allow", ["component.select"]), ("fake", "allow", ["component.select"]),
            (None, "allow", ["component.select"]),
        ]:
            response = dict(valid, intentKind=intent_kind, decision=decision, capabilities=capabilities)
            with self.subTest(response=response), self.assertRaises(CompositionError):
                validate_composition_envelope(response)
        del valid["intentKind"]
        with self.assertRaises(CompositionError):
            validate_composition_envelope(valid)

    def test_fallback_rebuilds_all_valid_current_fixtures(self):
        for fixture in intent.FIXTURE_ROOT.glob("*.json"):
            current = json.loads(fixture.read_text(encoding="utf-8"))
            surface = SurfaceCompiler().compile(layout_plan_from_surface(current), current)
            self.assertEqual(intent._business(current), intent._business(surface))
            self.assertFalse(intent.validate_surface_spec(surface))

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_explicit_unknown_type_and_malformed_dsl_stop_before_compiler(self):
        valid_case = next(s for s in self.cases if "UC-001" in s["sourceIds"])
        for invalid_root in ({"kind": "new", "type": "FakeWidget"}, {}, None):
            case = copy.deepcopy(valid_case)
            case["fakeResponse"]["root"] = invalid_root
            row = run_intent_case(case, FAKE_CONFIG, offline=True)
            self.assertEqual(row["errorCode"], "invalid_layout_plan")
            self.assertEqual(row["calls"]["compiler"], 0)
            self.assertEqual(row["calls"]["llm"], 1)
            self.assertFalse(row["fallbackAttempted"])
            self.assertFalse(row["surfaceProduced"])

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_valid_but_wrong_plan_fails_explicit_oracle(self):
        case = copy.deepcopy(next(s for s in self.cases if "UC-001" in s["sourceIds"]))
        case["fakeResponse"]["root"] = layout_plan_from_surface(intent.current_surface(case))["root"]
        row = run_intent_case(case, FAKE_CONFIG, offline=True)
        self.assertTrue(row["semanticNoop"])
        self.assertFalse(row["semanticMatch"])
        self.assertEqual(row["httpStatus"], 200)

    @unittest.skipUnless(TestClient is not None, "FastAPI test runtime is not installed")
    def test_final_error_when_fallback_or_compiler_fails(self):
        case = next(case for case in self.cases if case["id"] == "PIC-105")
        with patch("backend.agent_service.router.layout_plan_from_surface",
                   side_effect=CompositionError("invalid_current_surface", ["invalid current"])):
            row = run_intent_case(case, FAKE_CONFIG, offline=True)
            self.assertEqual(row["httpStatus"], 422)
            self.assertEqual(row["fallbackErrorCode"], "invalid_current_surface")
            self.assertEqual(row["fallbackFailureStage"], "fallback-current-surface")
            self.assertFalse(row["surfaceProduced"])
        case = next(case for case in self.cases if case["id"] == "PIC-106")
        with patch("backend.agent_service.layout_plan.SurfaceCompiler.compile", side_effect=RuntimeError):
            row = run_intent_case(case, FAKE_CONFIG, offline=True)
            self.assertEqual(row["httpStatus"], 422)
            self.assertEqual(row["calls"]["llm"], 1)
            self.assertEqual(row["calls"]["compiler"], 2)
            self.assertEqual(row["firstFailureStage"], "compiler")
            self.assertFalse(row["surfaceProduced"])
        with patch("backend.agent_service.router.validate_surface_spec", side_effect=RuntimeError):
            row = run_intent_case(case, FAKE_CONFIG, offline=True)
            self.assertEqual(row["httpStatus"], 422)
            self.assertEqual(row["firstFailureStage"], "validator")
            self.assertFalse(row["surfaceProduced"])


if __name__ == "__main__":
    unittest.main()
