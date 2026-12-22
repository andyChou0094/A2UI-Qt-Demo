import json
import unittest

from backend.agent_service.capability_policy import load_capability_policy
from backend.agent_service.layout_plan import CompositionError
from backend.agent_service.llm_adapter import (
    build_constrained_messages,
    validate_composition_envelope,
)


class UnifiedCompositionEnvelopeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.policy = load_capability_policy()

    def valid(self):
        return {
            "decision": "allow",
            "intentKind": "layout",
            "capabilities": ["layout.gap-align-justify-weight"],
            "version": "0.1",
            "root": {"kind": "layout", "type": "Row", "children": []},
        }

    def test_allow_response_keeps_original_plan_shape(self):
        result = validate_composition_envelope(self.valid(), self.policy)
        self.assertEqual(result["decision"], "allow")
        self.assertEqual(set(result["plan"]), {"version", "root"})

    def test_reject_disabled_capability_is_gated(self):
        response = self.valid()
        response.update(decision="reject", intentKind="unsupported_capability", capabilities=["appearance.style"], root={})
        result = validate_composition_envelope(response, self.policy)
        self.assertIsNone(result["plan"])

    def test_unknown_capability_extra_field_and_type_fail_closed(self):
        cases = []
        value = self.valid()
        value["capabilities"] = ["unknown.capability"]
        cases.append(value)
        value = self.valid()
        value["extra"] = True
        cases.append(value)
        value = self.valid()
        value["decision"] = 1
        cases.append(value)
        for case in cases:
            with self.subTest(case=case):
                with self.assertRaises(CompositionError) as caught:
                    validate_composition_envelope(case, self.policy)
                self.assertEqual(caught.exception.code, "intent_uncertain")

    def test_allow_with_disabled_capability_is_inconsistent(self):
        response = self.valid()
        response["capabilities"] = ["appearance.style"]
        with self.assertRaises(CompositionError):
            validate_composition_envelope(response, self.policy)

    def test_reject_with_hallucinated_root_is_never_accepted(self):
        response = self.valid()
        response.update(decision="reject", intentKind="unsupported_capability", capabilities=["appearance.style"])
        result = validate_composition_envelope(response, self.policy)
        self.assertEqual(result["decision"], "reject")
        self.assertIsNone(result["plan"])

    def test_prompt_documents_width_ratio_and_rejection_root(self):
        messages = build_constrained_messages("宽度 2:1", {}, {"components": []}, self.policy)
        system = messages[0]["content"]
        self.assertIn("width", system.lower())
        self.assertIn('"root":{}', system)
        self.assertIn("appearance.style", system)
        context = json.loads(messages[1]["content"])
        self.assertEqual(set(context), {"instruction", "currentSurface", "effectiveCatalog"})


if __name__ == "__main__":
    unittest.main()
