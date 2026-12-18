## Why

当前链路只能证明 LayoutPlan 与 SurfaceSpec 合法，不能证明它完整满足用户意图。`PB-048` 已确认“修改背景颜色和字体”这类关闭能力可能被 Provider 静默忽略并生成合法但等价的布局，最终被界面误报为编排成功，因此需要先补齐确定性的能力边界，阻止越界意图和混合意图产生假成功。

## What Changes

- 增加版本化的编排能力策略，明确当前只开放组件选择、增删和 Row/Column 布局能力，并关闭任意样式、行为 Action、代码修改、数据请求及协议外布局能力。
- 在 Provider 调用前增加高精度 Intent Guard；明确命中关闭能力时返回 `unsupported_capability`，不调用 Provider、Compiler 或 Renderer。
- 对同时包含支持与关闭能力的混合意图采用原子拒绝，不静默执行可支持部分。
- 保持现有 LayoutPlan、SurfaceSpec、Catalog、稳定 ID、双重校验和 Renderer 原子提交合同不变；现有 Grid、Dock 等 `unsupported_layout` 对外行为继续兼容。
- Qt HostShell 增加 `unsupported_capability` 的中文、可行动提示，并明确界面与宿主主题未发生变化。
- 将 `PB-048` 的新预期加入独立 v2 回归，断言 Provider 零调用、Renderer 零提交、Surface 与主题不变；既有 v1 审计语料不被改写。
- 为能力类别的直接表达、同义表达、否定表达、混合意图、名称碰撞和 Prompt injection 增加确定性测试；每个功能点完成后运行定向冒烟和完整离线回归。
- 增加语义 no-op 验证闭环：从历史观察和能力边界变形中生成带稳定来源 ID 的版本化测试集，分别执行离线门禁与经明确授权的真实 Provider 重放，并按固定分母统计受控拒绝、`unknown`、误拒绝、语义 no-op、下游调用和状态保留结果。

## Capabilities

### New Capabilities

- `composition-capability-policy`: 定义编排能力策略、确定性 Intent Guard、关闭能力与混合意图的原子拒绝语义，以及不误拒绝合法组件名称的边界。

### Modified Capabilities

- `agent-surface-composition`: `/compose` 在生成 LayoutPlan 前执行能力判定，并对明确越界请求返回结构化 `unsupported_capability`，且不得进入后续编排链路。
- `host-ui-presentation`: HostShell 识别新的能力错误码，显示中文能力边界及页面未变化提示，并允许用户随后继续合法编排。
- `provider-runtime-acceptance`: 增加 `PB-048` 的 v2 固定回归与零外部调用、零提交、状态不变断言，同时保留 v1 历史结果。

## Impact

- 后端：`backend/agent_service/` 新增能力策略加载和 Intent Guard，并在 `/compose` Provider 调用前接入。
- 共享合同：`shared/protocol/` 增加版本化能力策略；`shared/evaluation/` 增加 v2 最小回归数据，不修改 LayoutPlan/SurfaceSpec Schema。
- Qt 前端：`HostShell` 增加 `unsupported_capability` 的中文诊断映射，不修改 Renderer 或业务 QWidget。
- 测试：新增能力判定单元测试、`/compose` 集成测试、Qt 页面保留/后续恢复测试及 runner 回归测试；生成语义 no-op 候选集并执行离线门禁、真实 Provider 重放和结果统计；现有 backend、frontend、工具链和 UI smoke 继续作为回归门禁。
- 本 change 不引入异步 Provider、线程池、限流、缓存、重试、熔断、真实组件或新的布局/样式能力，这些按后续独立 change 推进。
