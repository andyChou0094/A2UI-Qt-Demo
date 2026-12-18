"""Closed, versioned composition capability policy loading."""

import json
from collections import namedtuple
from pathlib import Path
from types import MappingProxyType


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_POLICY_PATH = (
    ROOT / "shared" / "protocol" / "composition-capabilities-v0.1.json"
)
SUPPORTED_POLICY_VERSION = "0.1"
CAPABILITY_STATES = {
    "component.select": True,
    "component.add-remove": True,
    "layout.row-column": True,
    "layout.gap-align-justify-weight": True,
    "appearance.style": False,
    "behavior.action": False,
    "code.modify": False,
    "data.request": False,
    "layout.grid-dock-splitter-wrap-overlay-responsive": False,
}

CAPABILITY_DESCRIPTIONS = {
    "component.select": "选择已注册组件，并按请求调整其顺序或位置。",
    "component.add-remove": "添加或移除已注册的业务组件。",
    "layout.row-column": "使用 Row 或 Column 组织组件，并在横向与纵向之间切换。",
    "layout.gap-align-justify-weight": "调整间距、对齐、分布、权重和宽度比例；第一行和组件位置属于此能力。",
    "appearance.style": "关闭：颜色、字体、主题、QSS 或其他样式修改。",
    "behavior.action": "关闭：点击事件、Action、信号、槽和快捷键。",
    "code.modify": "关闭：代码、脚本、命令或运行时逻辑修改。",
    "data.request": "关闭：网络、API、数据库和外部数据请求。",
    "layout.grid-dock-splitter-wrap-overlay-responsive": "关闭：Grid、Dock、Splitter、Wrap、Overlay、Responsive 及其他协议外布局。",
}


class CapabilityPolicyError(ValueError):
    """Raised when the authoritative capability policy is unavailable or invalid."""


class CapabilityPolicy(namedtuple("CapabilityPolicyBase", ("policy_version", "capabilities"))):
    __slots__ = ()

    def enabled(self, name):
        return self.capabilities[name]

    def description(self, name):
        return CAPABILITY_DESCRIPTIONS[name]


def _invalid(message):
    raise CapabilityPolicyError("Invalid composition capability policy: " + message)


def load_capability_policy(path=DEFAULT_POLICY_PATH):
    """Load and validate the policy once, returning an immutable snapshot."""
    policy_path = Path(path)
    try:
        document = json.loads(policy_path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, ValueError) as error:
        raise CapabilityPolicyError(
            "Composition capability policy could not be loaded: {}".format(error)
        )
    if not isinstance(document, dict) or set(document) != {
        "policyVersion", "capabilities"
    }:
        _invalid("top-level fields must be exactly policyVersion and capabilities")
    if document["policyVersion"] != SUPPORTED_POLICY_VERSION:
        _invalid("unsupported policyVersion")
    entries = document["capabilities"]
    if not isinstance(entries, list):
        _invalid("capabilities must be an array")
    states = {}
    for entry in entries:
        if not isinstance(entry, dict) or not set(entry).issubset({"name", "enabled", "description"}) \
                or not {"name", "enabled"}.issubset(entry):
            _invalid("capability fields must contain exactly name, enabled and optional description")
        name = entry["name"]
        enabled = entry["enabled"]
        if not isinstance(name, str) or name not in CAPABILITY_STATES:
            _invalid("unknown capability name")
        if name in states:
            _invalid("duplicate capability: " + name)
        if not isinstance(enabled, bool):
            _invalid("enabled must be boolean for " + name)
        if "description" in entry and entry["description"] != CAPABILITY_DESCRIPTIONS[name]:
            _invalid("description does not match the registered capability: " + name)
        states[name] = enabled
    if set(states) != set(CAPABILITY_STATES):
        missing = sorted(set(CAPABILITY_STATES).difference(states))
        _invalid("missing required capabilities: " + ", ".join(missing))
    mismatched = sorted(
        name for name, required_state in CAPABILITY_STATES.items()
        if states[name] is not required_state
    )
    if mismatched:
        _invalid("capability states do not match version 0.1: " + ", ".join(mismatched))
    return CapabilityPolicy(document["policyVersion"], MappingProxyType(states))
