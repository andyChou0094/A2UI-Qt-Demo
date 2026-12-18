## MODIFIED Requirements

### Requirement: `/compose` 先校验统一意图元数据再解析原 LayoutPlan

Agent Service SHALL 在最多一次 LLM 调用中获取原 LayoutPlan 及顶层 `decision`、`intentKind`、`capabilities` 元数据。服务端 SHALL 先校验意图类别、决策和 Capability Policy。只有允许的明确或模糊布局且能力全部启用时才剥离元数据进入既有 LayoutPlan Parser、SurfaceCompiler 和 Renderer 合同。禁止独立 Intent Classifier 或第二次模型调用。

#### Scenario: 合法宽度比例请求继续既有编排链路

- **WHEN** 用户请求“调整第一行计算器和计算历史组件宽度比 2:1”，统一响应为合法 `allow/layout` 并包含启用布局能力及合法原 plan
- **THEN** `/compose` 提取原 LayoutPlan，经过 Parser—Compiler—Validator 返回完整有效 Surface，保留对应业务 ID 与权重比例

#### Scenario: 关闭能力在 LayoutPlan 解析前被拒绝

- **WHEN** 统一响应为合法拒绝并包含关闭的 `appearance.style`、`behavior.action`、`code.modify` 或 `data.request`
- **THEN** `/compose` 返回 HTTP 422、`unsupported_capability`、`stage=intent`，Parser、Compiler、Renderer 调用为 0

#### Scenario: 协议外布局保持兼容错误映射

- **WHEN** 统一响应为合法拒绝且所含关闭能力仅为 Grid、Dock、Splitter、Wrap、Overlay 或 Responsive
- **THEN** `/compose` 返回 HTTP 422、`unsupported_layout`、`stage=intent`，无可提交 Surface

#### Scenario: 未注册组件和非编排请求得到明确拒绝

- **WHEN** 统一响应为合法 `reject/unknown_component` 或 `reject/non_layout`
- **THEN** `/compose` 分别返回 HTTP 422、`unknown_component` 或 `non_layout_request`，`stage=intent`，给出稳定 reason 与引导诊断，无 Surface、无下游调用，无部分提交

### Requirement: 统一响应失败保持页面状态原子性

模型超时、无效元数据、未知能力、决策与策略矛盾 SHALL 在 Parser 前结束请求。合法拒绝响应 SHALL 使用对应类别错误并忽略 root。正常明确允许响应的非法 `version/root` SHALL 使用既有 `invalid_layout_plan` 或 `unsupported_layout` 错误，非法 plan 不进入 Compiler 或 Renderer。模糊允许响应的非法 plan 只允许进入另一个经独立校验的确定性备用计划流程。任何最终失败 SHALL 保留最后有效 Surface、业务 QWidget 状态与宿主主题。

#### Scenario: 统一模型不确定时下游调用为零

- **WHEN** 一次模型调用返回缺失字段、非法能力或 `allow` 携带关闭能力
- **THEN** `/compose` 返回 `intent_uncertain`、`stage=intent`、`reason=intent.uncertain`、`retryable=true`，Parser、Compiler、Renderer 调用为 0

#### Scenario: 拒绝响应携带非空 root 时保留关闭能力错误

- **WHEN** 一次模型调用返回合法拒绝和非空 root
- **THEN** 服务端使用对应拒绝类别的稳定错误码，不解析 root、不产生 Surface

#### Scenario: 允许响应的非法 LayoutPlan 使用既有错误

- **WHEN** 响应为合法 `allow/layout` 但原计划字段、Catalog 组件或 existing ID 校验不通过
- **THEN** `/compose` 返回既有 LayoutPlan 错误，非法计划只进入 Parser 校验、不调用 Compiler/Renderer，用户可以修改请求后重试

## ADDED Requirements

### Requirement: 模糊编排以可渲染的合规 DSL 为目标

确认具有编排目的且无关闭能力的 `allow/ambiguous_layout` SHALL 生成一份可通过既有 LayoutPlan、SurfaceSpec 和 Qt Validator/Renderer 的完整布局。系统 SHALL NOT 因位置或指代不清本身返回拒绝。模型可在已注册组件和受控布局内选择合理解释；SHALL 返回额外的稳定成功提示 `notice.code=ambiguous_layout`，引导用户进一步指定位置、实例和方向。正常成功响应 `{"surface": ...}` SHALL 继续兼容。

#### Scenario: 模糊但合法计划成功提交

- **WHEN** 模型以 `allow/ambiguous_layout` 生成通过全部校验的 LayoutPlan
- **THEN** `/compose` 返回 HTTP 200 和完整 Surface，Qt 正常渲染；无需断言唯一的组件顺序、位置或比例即可通过模糊场景验收

#### Scenario: 模糊计划非法时使用安全的备用 DSL

- **WHEN** 模型元数据已验证为 `allow/ambiguous_layout`，但 `version/root` 在 DSL 校验或编译后的结果校验失败
- **THEN** Agent Service SHALL 仅在 current Surface 合法并且能够构造经相同 Parser、Compiler、Validator 复核的备用 LayoutPlan 时返回完整可渲染 Surface 及 `notice.code=ambiguous_layout_fallback`；非法原计划不被应用，备用计划仅保留当前合法业务叶和布局关系，且报告原模型失败及备用计划逻辑

#### Scenario: 所有可用路径均失败

- **WHEN** current Surface 无效、备用计划也未通过校验、Provider 无法可靠分类或 Qt Renderer 应用失败
- **THEN** 系统返回对应明确错误并显示中文可操作引导，保留最后有效页面；请求 SHALL NOT 因失败而应用未验证计划、自动恢复默认页面或伪造已满足请求的成功提示
