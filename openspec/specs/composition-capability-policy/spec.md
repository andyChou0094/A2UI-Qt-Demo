# composition-capability-policy Specification

## Purpose

定义版本化能力策略的启用边界，供统一模型 Prompt 与服务端确定性校验共用，确保模型只能声明已注册能力，并在执行 LayoutPlan 之前阻断关闭能力。

## Requirements

### Requirement: 版本化能力策略是编排动作的权威边界
系统 SHALL 加载一份封闭且版本化的能力策略，分别声明当前开放的组件选择、组件增删、Row/Column 及允许布局属性能力，以及关闭的任意样式、行为 Action、代码修改、数据请求和协议外布局能力。能力策略 SHALL 与 Component Catalog 分离，且 SHALL NOT 扩展 LayoutPlan、SurfaceSpec 或 Renderer 的表达能力。

#### Scenario: 加载有效能力策略
- **WHEN** 应用启动并加载版本受支持、字段封闭、能力名称唯一且包含必要能力集合的策略
- **THEN** Backend 使用该只读策略快照判定本次运行允许的编排动作

#### Scenario: 能力策略无效时失败关闭
- **WHEN** 策略缺失、版本不受支持、包含额外字段、能力重复或缺少必要能力
- **THEN** 编排能力不可用且系统给出明确配置诊断，不得跳过能力检查后调用 Provider

### Requirement: 能力策略为统一模型提供操作描述

Capability Policy SHALL 为每项固定能力提供稳定的能力 ID、启用状态与简短操作描述。组件选择、增删、Row/Column、间距、对齐、分布、权重及宽度比例 SHALL 属于已启用能力；样式、行为、代码、数据及协议外布局 SHALL 保持关闭。服务端 SHALL 根据同一策略校验模型返回的能力 ID 和状态。

#### Scenario: 合法布局与组件名称碰撞

- **WHEN** 用户只要求排列已注册组件，即使组件名称包含“背景”“字体”或“脚本”等词
- **THEN** 统一模型应按 Catalog 的组件语义识别布局能力，服务端按能力元数据门控，而不使用词表直接拒绝合法布局

#### Scenario: 明确否定的关闭能力不构成操作需求

- **WHEN** 用户要求“不要修改字体，只把计算器放在左边”
- **THEN** 统一模型应仅声明实际请求的已启用布局能力，由服务端校验后继续编排

### Requirement: 混合意图采用原子拒绝

统一响应 SHALL 声明用户所请求的全部能力。出现关闭能力时 SHALL 整体拒绝，不提交可支持部分。

#### Scenario: 布局与样式混合请求整体拒绝

- **WHEN** 模型识别用户要求“把计算器放左边，并把背景改成蓝色”，并返回包含 `appearance.style` 的拒绝元数据
- **THEN** 服务端拒绝整次请求，Parser、Compiler、Renderer 调用为 0，布局和宿主主题均保持不变
