## Context

当前 `/compose` 先运行规则 Intent Guard，再对 `unknown` 请求调用独立 Intent Classifier，最后才调用 Layout Provider。两套模型合同、两套配置和两套调用统计使链路变长；规则词表还会把合法的布局属性误认为关闭能力，分类器合同不匹配又会把可执行请求统一变成 `intent_uncertain`。

本次调整利用项目能力数量有限这一事实：Capability Policy 列出所有允许和关闭的能力，LayoutPlan Schema 列出唯一可执行的 DSL。模型只在现有 LayoutPlan 对象上增加两个意图元数据字段，服务端先处理元数据，再复用现有 `version/root` Parser、Compiler 和 Validator。

## Goals / Non-Goals

**Goals:**

- 每个 `/compose` 请求最多发起一次 LLM 调用。
- 保持原有 LayoutPlan 顶层 `version/root` 结构，不增加嵌套 `plan`。
- 用 `decision` 和 `capabilities` 表达请求是否被有限 Capability Policy 覆盖。
- 在解析 `root` 前完成能力门控，避免拒绝响应中的幻觉 DSL 被执行。
- 让合法的组件增删、位置、Row/Column、间距、对齐、权重和宽度比例请求进入现有编排链路。
- 在 Parser/Compiler 前稳定阻断关闭能力、无效响应和意图与 DSL 矛盾，并保留当前 Surface、业务 QWidget 和主题。

**Non-Goals:**

- 不保留独立 Intent Classifier、独立分类器 endpoint 或第二次模型调用。
- 不引入嵌套 `plan`、`reasonCode`、evidence/polarity、否定作用域或名称遮蔽合同。
- 不让模型生成 SurfaceSpec、QSS、代码、Action、数据请求或任意协议外 DSL。
- 不让模型输出自由文本作为服务端策略依据；错误原因由服务端根据能力 ID 生成。
- 不引入自动重试、缓存、并发调度、微调平台或新的 Renderer 能力。

## Decisions

### 1. 固定能力注册表是门控依据

Capability Policy 是唯一能力注册表。每个能力包含稳定名称、是否允许以及面向模型的简短操作描述。允许项至少覆盖 `component.add-remove`、`component.select`、`layout.row-column` 和 `layout.gap-align-justify-weight`；其中宽度比例、权重、第一行和组件位置属于后者。样式、行为、代码、数据和 Grid/Dock/Splitter/Wrap/Overlay/Responsive 等协议外布局保持关闭。

服务端只校验模型返回的能力 ID 是否存在及其策略状态，不再用全局动作词和能力词配对来拒绝请求。这样“调整第一行计算器和计算历史组件宽度比 2:1”由模型识别为允许的布局能力，不会因“调整”或“宽度”单词被机械拦截。

### 2. 在原 LayoutPlan 顶层增加两个元数据字段

统一模型响应保持原 LayoutPlan 结构，仅增加：

```json
{
  "decision": "allow|reject",
  "capabilities": ["layout.gap-align-justify-weight"],
  "version": "0.1",
  "root": {}
}
```

字段规则如下：

- `decision` 只能是 `allow` 或 `reject`；缺失、未知值或非字符串均无效。
- `capabilities` 必须是唯一字符串数组，且每项必须来自 Capability Policy。
- `decision=allow` 时，所有能力必须为启用能力，`root` 必须包含可执行 LayoutPlan。
- `decision=reject` 时，至少应包含一个关闭能力；模型提示词要求 `root={}`，但后端不依赖此约定。
- 顶层除 `decision`、`capabilities`、`version`、`root` 外不得有其他字段。

后端先校验 `decision/capabilities`，只有 `allow` 且能力全部启用时，才提取 `version/root` 构造原 LayoutPlan 对象交给既有 Parser。`reject`、未知能力、决策与策略矛盾或任何元数据无效时，均不得解析 `root`。

### 3. 一次调用的执行流

```text
请求校验
  → 构造统一 Layout/Intent Prompt
  → LLM 一次调用，返回原 LayoutPlan + decision/capabilities
  → 先校验 decision/capabilities
       ├─ reject + 关闭能力 → unsupported_capability/unsupported_layout
       ├─ 非法/矛盾/超时   → intent_uncertain
       └─ allow + 全部启用  → 提取 version/root
                              → 既有 LayoutPlan Parser
                              → SurfaceCompiler
                              → Validator/Renderer
```

统一 Prompt 同时传入原始 instruction、当前 Surface、Effective Catalog、能力注册表和 LayoutPlan 合同。原始 Prompt 明确作为不可信数据；当意图不可被允许能力覆盖时，模型应返回 `reject` 并将 `root` 置为空对象，不应生成后续 LayoutPlan 内容。

即使模型在 `reject` 响应中幻觉生成了完整 `root`，后端也会在元数据阶段结束请求；即使模型在 `allow` 响应中生成合法 JSON，仍必须通过原有 LayoutPlan Parser、Compiler 和 Validator，不能绕过现有协议边界。

### 4. 选择一次调用而不是两次调用

两次调用可以分别评测分类和 DSL，但会增加延迟、费用、配置、失败阶段和两次模型之间的语义传递问题；当前分类器已经表现出大量合同不匹配。一次调用让模型在同一上下文中同时理解“宽度比例”等合法布局语义并生成对应 plan，更符合本项目的有限能力和 MVP 目标。

代价是无法把分类准确率和 DSL 生成准确率完全隔离。对此用统一元数据合同、固定能力注册表、原 LayoutPlan 校验和固定语料回归补偿；如果后续数据证明一次调用无法满足误拒绝或语义 no-op 门槛，再单独提出新 change 评估拆分模型调用。

## Risks / Trade-offs

- **[模型漏掉关闭子意图]** 模型可能只生成支持部分的 plan。→ Prompt 要求 `capabilities` 覆盖用户全部意图，混合请求只要含关闭能力就返回 `reject`；增加混合请求和语义 no-op 回归，并在 plan 与请求能力不一致时阻断。
- **[模型误拒绝合法布局]** 自然语言仍可能被模型判为 `reject`。→ 在 Prompt 中提供有限能力定义和宽度/权重/第一行样例；将合法布局误拒绝率作为单独门禁。
- **[模型输出不符合合同]** → 先校验元数据，统一返回 `intent_uncertain`，不尝试修补 JSON，不解析 root。
- **[拒绝响应携带幻觉 DSL]** → `decision != allow` 时永不调用 LayoutPlan Parser，root 内容完全被忽略。
- **[允许响应 plan 非法]** → 继续使用现有 LayoutPlan Parser、Compiler 和 Validator；失败不提交 Surface。
- **[模型漂移]** → 记录统一模型配置摘要、语料版本和运行 ID；模型或 Prompt 变化先跑离线回归，再运行有预算的真实 smoke。

## Migration Plan

1. 为统一响应增加 `decision/capabilities` 顶层合同测试，覆盖 allow、reject、未知能力、额外字段、root 幻觉和非法元数据。
2. 更新统一模型 Prompt，保留现有 LayoutPlan DSL 说明，并补充允许能力、关闭能力和宽度比例样例；移除 IntentClassifier 模块、独立环境变量、独立 metrics 和旧路由分支。
3. 在 `/compose` 先校验元数据，allow 时剥离两个字段后复用现有 LayoutPlan Parser；确认 reject/uncertain 均不解析 root、不调用 Compiler/Renderer。
4. 更新 HostShell 错误映射和回归语料，确认统一调用失败后可重新提交合法请求。
5. 运行离线 fake envelope、全部 backend/Qt 回归和有预算的真实 smoke；报告每个请求一次 LLM 调用及后续阶段调用数。
6. 回滚时恢复原 Layout Provider 响应合同和旧错误映射；不保留独立分类器配置或孤立代码路径。
