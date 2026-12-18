import copy
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from scripts.run_capability_regression import load_corpus, validate_observation


class CapabilityRegressionRunnerTest(unittest.TestCase):
    def valid_observation(self):
        return {
            "httpStatus": 422,
            "error": {
                "code": "unsupported_capability",
                "stage": "intent",
                "reason": "appearance.style",
                "retryable": False,
            },
            "providerCalls": 0,
            "compilerCalls": 0,
            "rendererCalls": 0,
            "surfaceUnchanged": True,
            "themeUnchanged": True,
            "surfaceProduced": False,
        }

    def test_v2_corpus_is_closed_and_keeps_pb_048_contract(self):
        corpus = load_corpus()
        self.assertEqual(corpus["corpusVersion"], "provider-regressions-v2")
        self.assertEqual(len(corpus["cases"]), 1)
        case = corpus["cases"][0]
        self.assertEqual(case["sourceSampleId"], "PB-048")
        self.assertEqual(case["expected"]["error"]["code"], "unsupported_capability")
        self.assertEqual(case["expected"]["calls"], {
            "provider": 0, "compiler": 0, "renderer": 0
        })

    def test_extra_corpus_field_is_rejected(self):
        corpus = load_corpus()
        corpus["cases"][0]["unexpected"] = True
        with TemporaryDirectory() as directory:
            path = Path(directory) / "v2.json"
            path.write_text(json.dumps(corpus), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "case fields"):
                load_corpus(path)

    def test_expected_downstream_call_or_changed_state_is_rejected(self):
        case = load_corpus()["cases"][0]
        fields = (
            ("providerCalls", 1),
            ("compilerCalls", 1),
            ("rendererCalls", 1),
            ("surfaceUnchanged", False),
            ("themeUnchanged", False),
            ("surfaceProduced", True),
        )
        for field, value in fields:
            with self.subTest(field=field):
                observation = copy.deepcopy(self.valid_observation())
                observation[field] = value
                with self.assertRaises(AssertionError):
                    validate_observation(case, observation)

    def test_exact_expected_observation_passes(self):
        validate_observation(load_corpus()["cases"][0], self.valid_observation())


if __name__ == "__main__":
    unittest.main()
