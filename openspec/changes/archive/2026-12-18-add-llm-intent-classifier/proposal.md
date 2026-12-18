## Why

当前方案把规则 Intent Guard、独立 Intent Classifier 和 Layout Provider 串成两次模型调用。规则词表会误伤合法的布局请求，独立分类器又经常因为输出合同不匹配而返回 `intent_uncertain`，增加延迟和配置复杂度，却没有稳定改善请求成功率。项目允许的编排能力数量有限，可以由固定 Capability Policy 列举，因此更适合让一次受约束的模型调用同时完成意图判断和 LayoutPlan 生成，再由服务端做最终校验。

## What Changes

- 以版本化 Capability Policy 作为唯一能力注册表，明确组件增删、组件选择/调换位置、Row/Column、间距/对齐/权重/宽度比例，以及明确关闭的样式、行为、代码、数据和协议外布局能力。
- 将 `/compose` 改为一次统一模型调用。模型在原有 LayoutPlan 顶层增加 `decision` 和 `capabilities` 两个元数据字段，继续使用原有 `version` 和 `root` DSL 结构；不引入嵌套 `plan` 或自由文本 `reasonCode`。
- 服务端先校验 `decision` 和 `capabilities`，再决定是否解析 `version/root`：只有 `decision=allow` 且能力全部属于已注册并启用的能力时，才剥离元数据并进入现有 LayoutPlan Parser；否则不解析 `root`。
- 对确认的关闭能力在 Parser/Compiler 前返回 `unsupported_capability` 或 `unsupported_layout`；模型超时、无效 JSON、字段矛盾、未知能力或 `allow` 与 DSL 不一致时返回 `intent_uncertain`，下游调用为零。
- 提示模型在拒绝响应中将 `root` 置为空对象，但后端不依赖空 `root` 判断拒绝，即使模型在拒绝响应中幻觉生成 LayoutPlan 也不会执行。
- 保留现有 LayoutPlan Schema、Parser、SurfaceCompiler、Validator、Renderer 和 HostShell 原子失败保护；合法的“调整第一行计算器和计算历史组件宽度比 2:1”应作为允许的宽度/权重布局请求继续编排。
- 删除独立 Intent Classifier 接口、独立 endpoint/model/key/timeout、分类器独立调用统计、evidence/polarity/否定作用域/名称遮蔽合同和分类器专用真实重放流程，避免项目逻辑膨胀。
- **BREAKING**：不再保留“规则 unknown 放行到 Layout Provider”的旧行为；统一模型无法形成可验证的 allow 决策时返回 `intent_uncertain`。

## Capabilities

### New Capabilities

- `semantic-intent-classification`: 定义一次统一模型调用的 `decision/capabilities` 元数据、有限能力注册表、原 LayoutPlan 兼容响应和不确定回退。

### Modified Capabilities

- `agent-surface-composition`: 在解析原有 LayoutPlan 前校验一次统一模型的意图元数据，并对拒绝、不确定和元数据与 DSL 矛盾执行下游零调用保护。
- `host-ui-presentation`: 展示统一调用产生的 `unsupported_capability`、`unsupported_layout` 和 `intent_uncertain`，保持当前页面和宿主状态。
- `provider-runtime-acceptance`: 按单次模型调用评测意图元数据、原 LayoutPlan、错误码、下游调用和页面状态，不再拆分分类器与 Layout Provider 分母。

## Impact

- Backend：收敛 `llm_adapter` 和 `/compose` 的响应合同，增加元数据门控并在通过后复用现有 LayoutPlan Parser；移除独立 IntentClassifier 模块、配置和路由分支。
- Shared protocol/evaluation：补充允许能力的操作描述和一次调用的版本化回归语料；不改变原有 LayoutPlan `version/root` 结构，不扩展 SurfaceSpec、Catalog 或 Renderer 的能力边界。
- Qt：保留现有结构化错误展示，只补充统一调用失败和不支持能力的中文提示；不修改 Renderer、业务 QWidget 或宿主主题。
- Provider 运行：每个 `/compose` 请求最多一次 LLM 调用，使用现有 Layout Provider 配置；记录统一模型调用、Compiler 和 Renderer 的调用数及延迟。
- Non-goals：不引入独立分类模型、二次模型调用、嵌套 plan envelope、自动重试、缓存、并发调度、复杂意图后验、自由文本 DSL 或模型可修改的权限策略。
