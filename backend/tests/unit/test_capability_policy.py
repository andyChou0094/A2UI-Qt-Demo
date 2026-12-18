import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from backend.agent_service.capability_policy import (
    CAPABILITY_STATES,
    CapabilityPolicyError,
    load_capability_policy,
)


class CapabilityPolicyTest(unittest.TestCase):
    def setUp(self):
        self.directory = TemporaryDirectory()
        self.path = Path(self.directory.name) / "policy.json"

    def tearDown(self):
        self.directory.cleanup()

    def write(self, document):
        self.path.write_text(json.dumps(document), encoding="utf-8")

    def valid_document(self):
        return {
            "policyVersion": "0.1",
            "capabilities": [
                {"name": name, "enabled": enabled}
                for name, enabled in CAPABILITY_STATES.items()
            ],
        }

    def test_valid_policy_loads_as_read_only_snapshot(self):
        self.write(self.valid_document())
        policy = load_capability_policy(self.path)
        self.assertEqual(policy.policy_version, "0.1")
        self.assertTrue(policy.enabled("component.select"))
        self.assertFalse(policy.enabled("appearance.style"))
        with self.assertRaises(TypeError):
            policy.capabilities["appearance.style"] = True

    def test_missing_policy_fails_closed(self):
        with self.assertRaisesRegex(CapabilityPolicyError, "could not be loaded"):
            load_capability_policy(self.path)

    def test_unsupported_version_is_rejected(self):
        document = self.valid_document()
        document["policyVersion"] = "9.9"
        self.write(document)
        with self.assertRaisesRegex(CapabilityPolicyError, "unsupported policyVersion"):
            load_capability_policy(self.path)

    def test_unknown_fields_are_rejected_at_both_levels(self):
        documents = []
        top_level = self.valid_document()
        top_level["extra"] = True
        documents.append(top_level)
        entry_level = self.valid_document()
        entry_level["capabilities"][0]["description"] = "not allowed"
        documents.append(entry_level)
        for document in documents:
            with self.subTest(document=document):
                self.write(document)
                with self.assertRaises(CapabilityPolicyError):
                    load_capability_policy(self.path)

    def test_duplicate_capability_is_rejected(self):
        document = self.valid_document()
        document["capabilities"].append(document["capabilities"][0].copy())
        self.write(document)
        with self.assertRaisesRegex(CapabilityPolicyError, "duplicate capability"):
            load_capability_policy(self.path)

    def test_missing_required_capability_is_rejected(self):
        document = self.valid_document()
        document["capabilities"] = document["capabilities"][:-1]
        self.write(document)
        with self.assertRaisesRegex(CapabilityPolicyError, "missing required capabilities"):
            load_capability_policy(self.path)

    def test_versioned_capability_state_cannot_be_silently_changed(self):
        document = self.valid_document()
        for capability in document["capabilities"]:
            if capability["name"] == "component.select":
                capability["enabled"] = False
                break
        self.write(document)
        with self.assertRaisesRegex(CapabilityPolicyError, "states do not match"):
            load_capability_policy(self.path)


if __name__ == "__main__":
    unittest.main()
