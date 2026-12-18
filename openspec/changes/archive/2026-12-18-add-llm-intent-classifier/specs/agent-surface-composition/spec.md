## MODIFIED Requirements

### Requirement: `/compose` 先校验统一意图元数据再解析原 LayoutPlan

Agent Service SHALL 在一次 LLM 调用中获取原 LayoutPlan 及顶层 `decision`、`capabilities` 元数据。服务端 SHALL 先校验两个元数据字段和 Capability Policy；只有 `decision=allow` 且能力全部启用时，才剥离元数据并进入既有 LayoutPlan Parser、SurfaceCompiler 和 Renderer。不得调用独立 Intent Classifier 或进行第二次模型调用。

#### Scenario: 合法宽度比例请求继续既有编排链路

- **WHEN** 用户请求“调整第一行计算器和计算历史组件宽度比 2:1”，统一响应为 `decision=allow`，能力属于启用的布局能力且原 `version/root` plan 合法
- **THEN** `/compose` 提取原 LayoutPlan，进入现有 Parser—Compiler—Validator 链路，返回完整有效 Surface

#### Scenario: 关闭能力在 LayoutPlan 解析前被拒绝

- **WHEN** 统一响应为 `decision=reject`，并包含关闭的 `appearance.style`、`behavior.action`、`code.modify` 或 `data.request`
- **THEN** `/compose` 返回 HTTP 422、`code=unsupported_capability`、`stage=intent`，且 LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 协议外布局保持兼容错误映射

- **WHEN** 统一响应为 `decision=reject`，且 `capabilities` 只包含 Grid、Dock、Splitter、Wrap、Overlay 或 Responsive 能力
- **THEN** `/compose` 返回 HTTP 422、`code=unsupported_layout`、`stage=intent`，且不产生可提交 Surface

### Requirement: 统一响应失败保持页面状态原子性

模型超时、无效元数据、未知能力、决策与策略矛盾或拒绝响应携带任意 root 时，Agent Service SHALL 在 LayoutPlan Parser 前失败。允许响应的 `version/root` 若无法通过既有 LayoutPlan 合同，则由既有 Parser 返回 `invalid_layout_plan`，且不得进入 Compiler/Renderer。所有失败均不得提交新的 Surface。

#### Scenario: 统一模型不确定时下游调用为零

- **WHEN** 一次模型调用返回缺失字段、非法能力或 `decision=allow` 但包含关闭能力
- **THEN** `/compose` 返回 `intent_uncertain`、`stage=intent`、`reason=intent.uncertain`、`retryable=true`，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 拒绝响应携带非空 root 时保留关闭能力错误

- **WHEN** 一次模型调用返回合法的 `decision=reject` 和关闭能力，但携带非空 root
- **THEN** `/compose` 按关闭能力返回 `unsupported_capability` 或 `unsupported_layout`，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 允许响应的非法 LayoutPlan 使用既有错误

- **WHEN** 一次模型调用返回合法的 `decision=allow` 和启用能力，但 `version/root` 无法通过既有 LayoutPlan Schema
- **THEN** `/compose` 返回既有 `invalid_layout_plan` 错误，LayoutPlan Parser 被调用，Compiler 和 Renderer 调用数均为 0
