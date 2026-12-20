## Why

现有真实 Provider 基线以 50 条较规整的 Prompt 为主，统一调用 change 仅新增 17 条适用真实重放的自然语言样本且尚未执行真实重放。需要用接近用户实际输入的多样语料验证意图识别、生成质量、失败提示和页面保护，并针对发现的问题调整编排链路。

## What Changes

- 建立独立版本的真实 Prompt 主语料，追溯原 50 条 Provider 基线及统一回归中的真实适用样本，扩充为首轮固定 140 条有明确类别、表达风格、初始 Surface、预期结果及可复核记录的样本。语料覆盖合法明确、能力越界、未注册组件、模糊编排和与编排无关的闲聊，重点增加口语、省略、错字、指代、否定、纠正、冗长混合、中英混用和不规范标点等个人输入风格。
- 对合法明确请求检查组件、位置、比例、增删和稳定 ID 等实际意图；对关闭能力和明确未注册组件整体拒绝并提示可用能力或组件；对纯闲聊拒绝并提示用户发起实际编排需求。
- 对具有编排目的但位置、顺序、指代等不明确的请求，允许模型选择合理的受控布局。验收只要求可通过合法 DSL 校验并完成 Qt 渲染，不因模糊本身拒绝，可显示中文改写建议。
- **BREAKING**：扩展统一模型响应的封闭意图类别字段，以区分模糊编排、明确未注册组件及闲聊。同样使用一次 LLM 调用，保留原 LayoutPlan `version/root`、能力白名单和 SurfaceSpec DSL，扩充后端结构化错误和可选成功提示，协调 Qt 客户端兼容。
- 增加可验证的兜底策略。模型输出非法 DSL 时保留真实失败证据；确认属于模糊编排时优先采用受控的可渲染备用计划，其他无法可靠生成或应用目标的情况保留当前页面并提示用户，不提交未验证结果。
- 完成离线故障注入与全量回归后，实际运行固定语料的真实 Provider `/compose` 请求，并对成功候选执行真实 Qt Validator/Renderer 验证。逐类报告意图满足、正确拒绝、模糊可渲染、兜底、调用次数与延迟等指标，保留失败样本和根因证据，后续修正与复验由独立 change `improve-provider-output-reliability` 承接。

## Capabilities

### New Capabilities

无。

### Modified Capabilities

- `semantic-intent-classification`: 区分五类自然语言请求，更新封闭意图元数据及其一致性校验。
- `agent-surface-composition`: 按意图类别执行允许、拒绝和模糊编排兜底，统一失效时保留当前 Surface。
- `host-ui-presentation`: 显示未注册组件、闲聊、模糊编排、兜底及非法 DSL 的可操作中文提示，保持原子提交。
- `provider-runtime-acceptance`: 扩充真实 Prompt 固定语料，执行分类型 oracle、真实 Provider 全量重放及 Qt 渲染验收。

## Impact

- Backend：`llm_adapter.py`、`router.py`、既有 LayoutPlan 校验及请求级指标；保留单次模型调用。
- Shared：统一模型响应 Schema、现有模型 Prompt、固定语料及样本 oracle，原 LayoutPlan/SurfaceSpec/Catalog 能力边界不扩张。
- Frontend：CompositionClient、HostShell 简明中文提示及错误恢复测试，复用 Qt Validator/Renderer。
- Evaluation：扩展现有真实回归 runner 及 Qt 渲染测试，按新语料独立保存脱敏报告；先冻结语料和验收规则，再执行真实请求。
- Docs：更新验证与评测报告、技术架构和开发状态，记录历史基线、首轮真实结果、后续修正与复验的迁移范围及剩余风险。
