"""Load the local Provider settings as data, with process overrides."""

import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_CONFIG = ROOT / "config" / "provider.local.env"
EXAMPLE_CONFIG = ROOT / "config" / "provider.local.env.example"
FIELDS = (
    "A2UI_LLM_ENDPOINT",
    "A2UI_LLM_MODEL",
    "A2UI_LLM_API_KEY",
    "A2UI_LLM_TIMEOUT_SECONDS",
    "A2UI_COMPOSITION_TIMEOUT_MS",
)


def _read_config(path, private):
    if path.is_symlink() or not path.is_file():
        raise ValueError("Provider 配置必须是普通文件")
    if private and path.stat().st_mode & 0o077:
        raise ValueError("Provider 配置权限过宽，要求 0600 或更严格")
    settings = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        name, separator, value = line.partition("=")
        if not separator or name not in FIELDS or not value:
            raise ValueError("Provider 配置包含无效字段")
        settings[name] = value
    return settings


def load_provider_settings():
    """Reuse the existing Provider file; the example supplies non-secret defaults."""
    settings = _read_config(EXAMPLE_CONFIG, private=False)
    example_key = settings.pop("A2UI_LLM_API_KEY", None)
    path = Path(os.environ.get("A2UI_PROVIDER_CONFIG") or DEFAULT_CONFIG)
    if path.exists() or path.is_symlink():
        settings.update(_read_config(path, private=True))
    if os.environ.get("deepseek_api"):
        settings["A2UI_LLM_API_KEY"] = os.environ["deepseek_api"]
    for name in FIELDS:
        if os.environ.get(name):
            settings[name] = os.environ[name]
    if settings.get("A2UI_LLM_API_KEY") == example_key:
        settings.pop("A2UI_LLM_API_KEY", None)
    return settings
