import json
import os
import unittest
import asyncio
try:
    import httpx2
except ImportError:
    httpx2 = None
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from backend.agent_service.llm_adapter import (
    ChatCompletionsLlmAdapter,
    LlmConfig, ProviderObservation,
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

    @unittest.skipUnless(httpx2, "HTTP async runtime unavailable")
    def test_request_audit_tracks_actual_payload_and_response_model(self):
        asyncio.run(self._test_request_audit())

    async def _test_request_audit(self):
        config = LlmConfig("https://provider.example/v1/chat/completions", "deepseek-flash", "secret", 1)
        for model in ("deepseek-flash", None):
            body = {"choices": [{"message": {"content": "{}"}}]}
            if model is not None:
                body["model"] = model
            sent = []

            def handler(request):
                sent.append(json.loads(request.content))
                self.assertEqual(request.headers["Authorization"], "Bearer secret")
                return httpx2.Response(200, json=body)

            observation = ProviderObservation()
            async with ChatCompletionsLlmAdapter(config, httpx2.MockTransport(handler)) as adapter:
                await adapter.generate_layout_plan("x", {}, {}, observation=observation)
            self.assertEqual(len(sent), 1)
            self.assertEqual(sent[0]["model"], config.model)
            self.assertEqual(sent[0]["temperature"], 0)
            self.assertEqual(sent[0]["response_format"], {"type": "json_object"})
            self.assertNotIn("thinking", sent[0])
            self.assertNotIn("reasoning_effort", sent[0])
            self.assertEqual(observation.request_settings, {key: sent[0].get(key) for key in
                ("model", "temperature", "thinking", "reasoning_effort", "response_format")})
            self.assertEqual(observation.response_model, model)
            self.assertEqual(observation.response_content, "{}")
            self.assertNotIn(config.api_key, json.dumps(observation.request_settings))

    @unittest.skipUnless(httpx2, "HTTP async runtime unavailable")
    def test_provider_echo_does_not_leak_credentials_in_audit(self):
        async def check():
            config = LlmConfig("https://provider.example/v1/chat/completions", "model", "secret", 1)
            body = {"model": "secret", "choices": [{"message": {"content": {"secret": ["secret"]}}}]}
            transport = httpx2.MockTransport(lambda _: httpx2.Response(200, json=body))
            observation = ProviderObservation()
            async with ChatCompletionsLlmAdapter(config, transport) as adapter:
                await adapter.generate_layout_plan("x", {}, {}, observation=observation)
            self.assertNotIn(config.api_key, json.dumps(vars(observation)))
        asyncio.run(check())

    def test_missing_configuration_fails_closed_as_intent_uncertain(self):
        loop = asyncio.new_event_loop()
        try:
            with self.assertRaises(CompositionError) as caught:
                loop.run_until_complete(UnavailableLlmAdapter().generate_layout_plan("x", {}, {}))
        finally:
            loop.close()
        self.assertEqual(caught.exception.code, "intent_uncertain")
        self.assertIn("LLM provider is not configured", caught.exception.diagnostics)


if __name__ == "__main__":
    unittest.main()
