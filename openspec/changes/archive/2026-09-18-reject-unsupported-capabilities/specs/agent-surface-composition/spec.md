## ADDED Requirements

### Requirement: 明确关闭能力在 Provider 前被拒绝
Agent Service SHALL 在调用 LLM Adapter 前使用本次运行的能力策略和 Effective Catalog 判定原始 Prompt。明确命中非布局关闭能力时，`/compose` SHALL 返回 HTTP 422 和错误码 `unsupported_capability`，并 SHALL NOT 调用 Provider、Surface Compiler 或产生可提交 Surface。

错误响应 SHALL 保留兼容字段 `code`、`message` 和 `diagnostics`，并为该错误提供 `stage=intent`、稳定能力 `reason` 与 `retryable=false`。错误消息 SHALL 明确新页面未被应用，且不得泄露 Provider 配置、凭据或敏感 Prompt。

#### Scenario: PB-048 在模型调用前被拒绝
- **WHEN** 用户提交“给页面设置蓝色背景和自定义字体”及一个有效 current Surface
- **THEN** `/compose` 返回 `unsupported_capability`、`stage=intent`、`reason=appearance.style`，Provider 和 Compiler 调用数均为 0，且响应不包含 Surface

#### Scenario: 支持请求继续既有编排链路
- **WHEN** 用户只要求将两个已注册组件左右排列
- **THEN** 能力门禁不改变既有 Provider、LayoutPlan、Compiler 和 Surface Validator 链路，并仍返回完整有效 Surface

## MODIFIED Requirements

### Requirement: 不可表达布局返回明确诊断
当用户请求 Grid、跨行列、重叠、wrap、Splitter、Dock 或响应式断点等 SurfaceSpec v0 无法表达的布局时，Agent Service SHALL 在 Intent Guard 或现有 LayoutPlan Validator 的首次确定阶段返回错误码 `unsupported_layout` 和可读诊断，SHALL NOT 生成近似 LayoutPlan 或 SurfaceSpec。若同一 Prompt 还包含样式、行为、代码或数据等非布局关闭能力，系统 SHALL 按混合意图整体拒绝并返回 `unsupported_capability`。

#### Scenario: Grid 跨列请求不被近似
- **WHEN** 用户要求 CalculationHistory 跨越网格两列且不包含其他关闭能力
- **THEN** `/compose` 返回 `unsupported_layout`，不产生可提交目标，且 Qt 客户端保留最后一个有效 Surface

#### Scenario: Grid 与样式混合请求整体拒绝
- **WHEN** 用户同时要求使用 Grid 并修改页面背景颜色
- **THEN** `/compose` 返回 `unsupported_capability`，不调用 Renderer，且布局与宿主主题均保持不变
