from pathlib import Path
import os


def default_workspace_path():
    configured = os.environ.get("A2UI_WORKSPACE_DB_PATH", "").strip()
    if configured:
        return Path(configured)
    data = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
    return data / "a2ui-qt-demo" / "workspace.sqlite3"


def credential_ttl():
    value = os.environ.get("A2UI_WORKSPACE_TOKEN_TTL_SECONDS", "28800")
    if not value.isascii() or not value.isdecimal() or not 0 < int(value) <= 31536000:
        raise ValueError("A2UI_WORKSPACE_TOKEN_TTL_SECONDS 必须为 1 至 31536000 的整数")
    return int(value)
