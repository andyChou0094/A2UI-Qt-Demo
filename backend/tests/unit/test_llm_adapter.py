import json
import os
import unittest
from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from backend.agent_service.llm_adapter import (
    ChatCompletionsLlmAdapter,
    LlmConfig,
    UnavailableLlmAdapter,
    build_constrained_messages,
    config_from_environment,
)
from backend.agent_service.layout_plan import CompositionError


class LlmAdapterTest(unittest.TestCase):
    def test_prompt_uses_only_instruction_current_surface_and_catalog(self):
        current = {"version": "0.1", "surfaceId": "main", "root": "root", "nodes": []}
        catalog = {"catalogVersion": "0.1", "components": []}
        messages = build_constrained_messages("左右排列", current, catalog)
        self.assertEqual([message["role"] for message in messages], ["system", "user"])
        context = json.loads(messages[1]["content"])
        self.assertEqual(
            set(context), {"instruction", "currentSurface", "effectiveCatalog"}
        )
        serialized = json.dumps(messages)
        self.assertNotIn("/api/calculations", serialized)
        self.assertIn('"kind":"existing"', messages[0]["content"])
        self.assertIn("Never emit surfaceId or nodes", messages[0]["content"])

    def test_provider_credentials_are_injected_only_from_configuration(self):
        environment = {
            "A2UI_LLM_ENDPOINT": "https://provider.example/v1/chat/completions",
            "A2UI_LLM_MODEL": "layout-model",
            "A2UI_LLM_API_KEY": "secret",
        }
        with patch.dict(os.environ, dict(environment, A2UI_PROVIDER_CONFIG="/nonexistent/provider.env"), clear=True):
            config = config_from_environment()
        self.assertEqual(config.endpoint, environment["A2UI_LLM_ENDPOINT"])
        self.assertEqual(config.model, "layout-model")
        self.assertEqual(config.api_key, "secret")

    def test_default_provider_timeout_allows_slow_composition(self):
        environment = {
            "A2UI_LLM_ENDPOINT": "https://provider.example/v1/chat/completions",
            "A2UI_LLM_MODEL": "layout-model",
            "A2UI_LLM_API_KEY": "secret",
        }
        with patch.dict(os.environ, dict(environment, A2UI_PROVIDER_CONFIG="/nonexistent/provider.env"), clear=True):
            config = config_from_environment()
        self.assertEqual(config.timeout_seconds, 90.0)

    def test_private_provider_config_reused_and_environment_overrides(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "provider.local.env"
            path.write_text("A2UI_LLM_ENDPOINT=https://configured.example/v1/chat/completions\n"
                            "A2UI_LLM_MODEL=configured-model\n"
                            "A2UI_LLM_API_KEY=fake-file-key\n"
                            "A2UI_LLM_TIMEOUT_SECONDS=41\n", encoding="utf-8")
            path.chmod(0o600)
            with patch.dict(os.environ, {"A2UI_PROVIDER_CONFIG": str(path)}, clear=True):
                first = config_from_environment()
                second = config_from_environment()
                self.assertEqual(first, second)
                self.assertEqual(first.endpoint, "https://configured.example/v1/chat/completions")
                self.assertEqual(first.model, "configured-model")
                self.assertEqual(first.api_key, "fake-file-key")
                self.assertEqual(first.timeout_seconds, 41)
                os.environ["A2UI_LLM_MODEL"] = "override-model"
                os.environ["deepseek_api"] = "fake-legacy-key"
                self.assertEqual(config_from_environment().model, "override-model")
                self.assertEqual(config_from_environment().api_key, "fake-legacy-key")
                os.environ["A2UI_LLM_API_KEY"] = "fake-env-key"
                self.assertEqual(config_from_environment().api_key, "fake-env-key")
                path.chmod(0o644)
                self.assertIsNone(config_from_environment())

    def test_example_config_never_provides_credentials(self):
        with TemporaryDirectory() as directory, patch.dict(
                os.environ, {"A2UI_PROVIDER_CONFIG": str(Path(directory) / "missing.env")}, clear=True):
            self.assertIsNone(config_from_environment())

    def test_adapter_exposes_raw_provider_content_for_acceptance_audit(self):
        config = LlmConfig(
            endpoint="https://provider.example/v1/chat/completions",
            model="layout-model",
            api_key="secret",
            timeout_seconds=1,
        )
        adapter = ChatCompletionsLlmAdapter(config)
        self.assertIsNone(adapter.last_response_content)

    def test_request_audit_tracks_actual_payload_and_response_model(self):
        config = LlmConfig("https://provider.example/v1/chat/completions", "deepseek-flash", "secret", 1)
        adapter = ChatCompletionsLlmAdapter(config)
        for model in ("deepseek-flash", None):
            body = {"choices": [{"message": {"content": "{}"}}]}
            if model is not None:
                body["model"] = model
            with patch("backend.agent_service.llm_adapter.urlopen",
                       return_value=BytesIO(json.dumps(body).encode())) as urlopen:
                adapter.generate_layout_plan("x", {}, {})
                request = urlopen.call_args[0][0]
                sent = json.loads(request.data.decode("utf-8"))
                self.assertEqual(sent["model"], config.model)
                self.assertEqual(sent["temperature"], 0)
                self.assertEqual(sent["response_format"], {"type": "json_object"})
                self.assertNotIn("thinking", sent)
                self.assertNotIn("reasoning_effort", sent)
                self.assertEqual(adapter.last_request_settings, {key: sent.get(key) for key in
                    ("model", "temperature", "thinking", "reasoning_effort", "response_format")})
                self.assertEqual(adapter.last_response_model, model)
                self.assertNotIn(config.api_key, json.dumps(adapter.last_request_settings))

    def test_missing_configuration_fails_closed_as_intent_uncertain(self):
        with self.assertRaises(CompositionError) as caught:
            UnavailableLlmAdapter().generate_layout_plan("x", {}, {})
        self.assertEqual(caught.exception.code, "intent_uncertain")
        self.assertIn("LLM provider is not configured", caught.exception.diagnostics)


if __name__ == "__main__":
    unittest.main()
