"""Deterministic, side-effect-free capability intent classification."""

import re
from collections import namedtuple


IntentDecision = namedtuple("IntentDecision", ("status", "reasons"))

_CLAUSE_SPLIT = re.compile(r"[，,。；;！？!?\n]+|(?:但是|但|不过|只是|只要)")
_NEGATION = re.compile(
    r"(?:不要|不需要|无需|请勿|禁止|别|不必|无须|不得|避免|并非|不是)"
)
_SUPPORTED = re.compile(
    r"(?:排列|布局|放(?:在|到)?|移(?:到|至)|添加|增加|新增|删除|移除|保留|选择|"
    r"Row|Column|横向|纵向|左右|上下|左边|右边|上面|下面|间距|对齐|权重|"
    # Generic protocol words are retained for backwards-compatible test and
    # DSL replay prompts; they do not grant any new capability.
    r"compose|empty)",
    re.IGNORECASE,
)

_ACTION = (
    r"设置|修改|更改|改变|改成|更换|换成|换|设为|变成|应用|使用|采用|自定义|调整|配置|"
    r"添加|增加|新增|创建|生成|编写|执行|运行|注入|编辑|替换|绑定|触发|实现|"
    r"请求|调用|访问|读取|写入|查询|获取|连接|下载|上传|提交|发送|切换|支持|"
    r"让|需要|要求|启用"
)

# A deliberately broader second-pass action vocabulary is used only after a
# classifier claims ``supported``.  It catches colloquial synonyms such as
# “调成/弄成” without making the inexpensive first-pass rule gate pay the
# semantic-classification cost for every request.
_SEMANTIC_ACTION = _ACTION + r"|调成|调为|改为|弄成|变为|换作|设成|change|set|make|turn"


def _pair(action, target, distance=12):
    return re.compile(
        r"(?:(?:" + action + r").{0," + str(distance) + r"}(?:" + target + r")|"
        r"(?:" + target + r").{0," + str(distance) + r"}(?:" + action + r"))",
        re.IGNORECASE,
    )


_RULES = (
    (
        "appearance.style",
        _pair(
            _ACTION,
            r"背景|前景|颜色|配色|字体|字号|字形|主题|样式|皮肤|QSS|CSS|style|font|color",
        ),
    ),
    (
        "behavior.action",
        _pair(
            _ACTION,
            r"Action|动作|点击|按钮事件|事件|信号|槽函数|快捷键|交互|行为",
        ),
    ),
    (
        "code.modify",
        _pair(
            _ACTION,
            r"代码|源码|脚本|JavaScript|Python|C\+\+|shell|命令",
        ),
    ),
    (
        "data.request",
        _pair(
            _ACTION,
            r"API|接口|网络|数据库|URL|数据源|HTTP|远程服务|外部数据|后端数据",
        ),
    ),
    (
        "layout.grid-dock-splitter-wrap-overlay-responsive",
        _pair(
            _ACTION + r"|跨越|跨",
            r"Grid|网格|跨行|跨列|Splitter|分隔器|Dock|停靠|Wrap|自动换行|"
            r"Overlay|重叠|浮层|响应式|断点",
            16,
        ),
    ),
)

_SEMANTIC_RULES = (
    ("appearance.style", _pair(_SEMANTIC_ACTION,
        r"背景|前景|颜色|配色|字体|字号|字形|主题|样式|皮肤|background|foreground|colour|color|QSS|CSS|style|font")),
    ("behavior.action", _pair(_SEMANTIC_ACTION,
        r"Action|动作|点击|按钮事件|事件|信号|槽函数|快捷键|交互|行为")),
    ("code.modify", _pair(_SEMANTIC_ACTION,
        r"代码|源码|脚本|JavaScript|Python|C\+\+|shell|命令")),
    ("data.request", _pair(_SEMANTIC_ACTION,
        r"API|接口|网络|数据库|URL|数据源|HTTP|远程服务|外部数据|后端数据")),
    ("layout.grid-dock-splitter-wrap-overlay-responsive", _pair(
        _SEMANTIC_ACTION + r"|跨越|跨",
        r"Grid|网格|跨行|跨列|Splitter|分隔器|Dock|停靠|Wrap|自动换行|Overlay|重叠|浮层|响应式|断点", 16)),
)


def _catalog_terms(effective_catalog):
    terms = set()
    if not isinstance(effective_catalog, dict):
        return terms
    for component in effective_catalog.get("components", []):
        if not isinstance(component, dict):
            continue
        for field in ("type", "name", "displayName", "description"):
            value = component.get(field)
            if isinstance(value, str) and len(value.strip()) >= 2:
                terms.add(value.strip())
        aliases = component.get("aliases", [])
        if isinstance(aliases, list):
            terms.update(
                alias.strip() for alias in aliases
                if isinstance(alias, str) and len(alias.strip()) >= 2
            )
    return terms


def _mask_catalog_names(prompt, effective_catalog):
    masked = prompt
    for term in sorted(_catalog_terms(effective_catalog), key=len, reverse=True):
        masked = re.sub(re.escape(term), " COMPONENT ", masked, flags=re.IGNORECASE)
    return masked


def evaluate_intent(prompt, effective_catalog, capability_policy):
    """Classify a prompt without I/O or mutation.

    Unsupported rules only apply to disabled capabilities in the supplied immutable
    policy. Unknown remains permissive and continues through the existing provider path.
    """
    if not isinstance(prompt, str) or not prompt.strip():
        return IntentDecision("unknown", ())
    masked = _mask_catalog_names(prompt, effective_catalog)
    positive_clauses = [
        clause.strip() for clause in _CLAUSE_SPLIT.split(masked)
        if clause.strip() and not _NEGATION.search(clause)
    ]
    reasons = []
    for reason, pattern in _RULES:
        if capability_policy.enabled(reason):
            continue
        if any(pattern.search(clause) for clause in positive_clauses):
            reasons.append(reason)
    if reasons:
        return IntentDecision("unsupported", tuple(reasons))
    if any(_SUPPORTED.search(clause) for clause in positive_clauses):
        return IntentDecision("supported", ())
    return IntentDecision("unknown", ())


def evaluate_semantic_intent(prompt, effective_catalog, capability_policy):
    """Second-pass synonym check used to prevent a classifier bypass.

    It is intentionally not called by the first-pass router decision.  This
    keeps the documented rule-then-classifier flow while allowing the service
    to reject a malicious or simply over-optimistic ``supported`` model result.
    """
    if not isinstance(prompt, str) or not prompt.strip():
        return IntentDecision("unknown", ())
    masked = _mask_catalog_names(prompt, effective_catalog)
    positive_clauses = [
        clause.strip() for clause in _CLAUSE_SPLIT.split(masked)
        if clause.strip() and not _NEGATION.search(clause)
    ]
    reasons = []
    for reason, pattern in _SEMANTIC_RULES:
        if capability_policy.enabled(reason):
            continue
        if any(pattern.search(clause) for clause in positive_clauses):
            reasons.append(reason)
    return IntentDecision("unsupported", tuple(reasons)) if reasons else IntentDecision("unknown", ())
