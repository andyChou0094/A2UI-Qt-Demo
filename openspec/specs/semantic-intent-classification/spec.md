# semantic-intent-classification Specification

## Purpose

定义一次统一 LLM 调用如何在原有 LayoutPlan 顶层增加 `decision` 和 `capabilities` 元数据。模型不能扩展 Capability Policy 或生成 LayoutPlan 之外的指令；服务端先执行元数据门控，再决定是否调用既有 LayoutPlan Parser。

## Requirements

### Requirement: 原 LayoutPlan 顶层使用封闭意图元数据

统一模型 SHALL 返回原 LayoutPlan 的 `version`、`root`，并增加 `decision`、`capabilities` 两个顶层字段。顶层不得出现其他字段；`decision` SHALL 为 `allow` 或 `reject`；`capabilities` SHALL 是唯一字符串数组，且每项来自当前 Capability Policy。不得引入嵌套 `plan` 或自由文本 `reasonCode`。

#### Scenario: 合法宽度比例请求保留原 DSL 结构

- **WHEN** 模型收到“调整第一行计算器和计算历史组件宽度比 2:1”、有效 current Surface、Effective Catalog 和 Capability Policy
- **THEN** 响应可以为 `decision=allow`，`capabilities` 包含启用的布局能力，并继续使用原有 `version/root` LayoutPlan 结构

#### Scenario: 关闭样式能力使用拒绝元数据

- **WHEN** 用户请求“把页面背景调成蓝色”
- **THEN** 响应为 `decision=reject`，`capabilities` 包含 `appearance.style`；模型应将 `root` 置为空对象，服务端不得解析该 `root`

#### Scenario: 模型越权字段被拒绝

- **WHEN** 模型返回嵌套 `plan`、SurfaceSpec、QSS、代码、凭据、策略修改字段或未知能力名称
- **THEN** 服务端在 LayoutPlan 解析前将响应视为无效并返回 `intent_uncertain`，不执行模型提供的额外内容

### Requirement: 后端先校验意图元数据再解析 LayoutPlan

服务端 SHALL 先校验 `decision` 和 `capabilities`，不得通过解析 `root` 来判断请求是否允许。只有 `decision=allow` 且所有能力均为启用能力时，服务端才可剥离两个元数据字段并将 `version/root` 交给既有 LayoutPlan Parser。`reject`、未知能力、决策与策略矛盾或元数据无效时 SHALL 不解析 `root`。

#### Scenario: 拒绝响应中的幻觉 DSL 不会执行

- **WHEN** 模型返回 `decision=reject`、关闭能力和一个非空的 LayoutPlan `root`
- **THEN** 服务端仍在元数据阶段拒绝请求，不调用 LayoutPlan Parser、Compiler 或 Renderer

#### Scenario: 允许决策包含关闭能力时不执行

- **WHEN** 模型返回 `decision=allow`，但 `capabilities` 包含 `appearance.style` 或其他关闭能力
- **THEN** 服务端将响应视为不一致并返回 `intent_uncertain`，不解析 `root`

### Requirement: 无法验证的统一响应安全回退

统一模型超时、不可用、返回无效 JSON、缺失 `decision/capabilities`、字段矛盾，或 `allow` 响应缺少 `version/root` 时，系统 SHALL 返回 `intent_uncertain`、`stage=intent`、`reason=intent.uncertain`、`retryable=true`，且 SHALL NOT 调用 SurfaceCompiler 或 Renderer。`version/root` 存在但不符合既有 LayoutPlan Schema 时，继续使用既有 `invalid_layout_plan` 合同。

#### Scenario: 统一模型故障保留当前页面

- **WHEN** 一次模型调用超时或响应无法通过元数据合同校验
- **THEN** `/compose` 返回 `intent_uncertain`，不包含 Surface，当前 Surface、业务 QWidget 和宿主主题保持不变
