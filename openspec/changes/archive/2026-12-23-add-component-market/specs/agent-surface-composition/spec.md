## ADDED Requirements

### Requirement: 确定性手动 LayoutPlan 编译接口

Backend SHALL 提供 `POST /surface/compile` 接收封闭的 `{currentSurface, plan}` 请求，遵循现有 LayoutPlan 和 SurfaceSpec v0.1 合同。接口 SHALL 以启动时的有效 Catalog 和 Capability Policy 对当前布局与目标计划实施校验，使用既有 Surface Compiler 分配新实例 ID、复用 `existing` ID，并执行目标 Surface 校验后返回 `{surface}`。接口 SHALL 不调用 LLM、读取业务数据或执行业务写入；不支持的类型、能力、字段、复杂度或实例约束 SHALL 返回现有结构化错误诊断。可用于组件市场点击添加和手动拖拽编辑中的候选生成。

#### Scenario: 无 Provider 的确定性编译
- **WHEN** 用户从有效空 Surface 或已有 Surface 提交合法计划
- **THEN** Backend 在零 LLM 调用条件下返回合法、确定性的完整 SurfaceSpec，原 `/compose` 及文档 API 行为兼容

#### Scenario: 计划引用未注册类型、重复身份或关闭能力
- **WHEN** 手动计划包含未授权组件、超出多实例限制、非法 `existing` 引用、协议外字段或未启用布局能力
- **THEN** 校验拒绝并返回结构化错误，响应不包含可提交 Surface，业务数据层无访问

#### Scenario: Catalog 摘要不一致或当前 Surface 无效
- **WHEN** 可信 Qt 客户端携带的 Catalog 摘要与 Backend 不一致，或当前布局未通过校验
- **THEN** 接口返回明确不一致或非法当前布局诊断，不生成目标

#### Scenario: 手动编辑计划保持身份并确定性编译
- **WHEN** 手动拖拽、移动、删除或构造嵌套布局后，Qt 提交由当前 Surface 转换并修改的目标计划
- **THEN** 接口复用同一 Compiler、Catalog、Policy 与 Validator，为 `new` 业务叶分配稳定 ID、保留 `existing` 业务 ID 与受控属性，并在无 LLM 调用的条件下返回完整目标
