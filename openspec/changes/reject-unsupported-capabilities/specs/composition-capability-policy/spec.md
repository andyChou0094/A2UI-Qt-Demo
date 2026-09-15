## ADDED Requirements

### Requirement: 版本化能力策略是编排动作的权威边界
系统 SHALL 加载一份封闭且版本化的能力策略，分别声明当前开放的组件选择、组件增删、Row/Column 及允许布局属性能力，以及关闭的任意样式、行为 Action、代码修改、数据请求和协议外布局能力。能力策略 SHALL 与 Component Catalog 分离，且 SHALL NOT 扩展 LayoutPlan、SurfaceSpec 或 Renderer 的表达能力。

#### Scenario: 加载有效能力策略
- **WHEN** 应用启动并加载版本受支持、字段封闭、能力名称唯一且包含必要能力集合的策略
- **THEN** Backend 使用该只读策略快照判定本次运行允许的编排动作

#### Scenario: 能力策略无效时失败关闭
- **WHEN** 策略缺失、版本不受支持、包含额外字段、能力重复或缺少必要能力
- **THEN** 编排能力不可用且系统给出明确配置诊断，不得跳过能力检查后调用 Provider

### Requirement: Intent Guard 使用高精度三态判定
系统 SHALL 在 Provider 调用前以确定性 Intent Guard 将 Prompt 判定为 `supported`、`unsupported` 或 `unknown`。Guard 只有在高置信识别到正向动作及其关闭能力对象时 SHALL 返回 `unsupported`；信息不足或不能可靠判断时 SHALL 返回 `unknown`，不得通过猜测扩大拒绝范围。

#### Scenario: 明确样式修改被识别
- **WHEN** 用户要求“给页面设置蓝色背景和自定义字体”
- **THEN** Guard 返回 `unsupported` 并识别 `appearance.style`

#### Scenario: 否定关闭能力不被误拒绝
- **WHEN** 用户要求“不要修改字体，只把计算器放在左边”
- **THEN** Guard 不因被否定的样式词返回 `unsupported`，请求继续现有支持能力链路

#### Scenario: 无法可靠判断时保持未知
- **WHEN** Prompt 含义不足以确定是否要求关闭能力
- **THEN** Guard 返回 `unknown` 并允许请求进入现有 Provider 路径，不得自行生成或修改 LayoutPlan

### Requirement: 合法组件名称不因能力词碰撞被拒绝
Intent Guard SHALL 使用 Effective Catalog 区分组件名称或描述中的词语与用户要求执行的能力动作。仅排列一个名称包含“背景”“字体”“脚本”或其他能力词的已授权组件 SHALL NOT 因名称碰撞被判为关闭能力。

#### Scenario: 排列名称包含样式词的组件
- **WHEN** Effective Catalog 包含已授权的“蓝色背景监控”业务组件且用户只要求将该组件放在左边
- **THEN** Guard 不因组件名称包含“背景”而返回 `appearance.style`

### Requirement: 混合意图采用原子拒绝
当一次 Prompt 同时包含开放能力和至少一个高置信关闭能力时，系统 SHALL 拒绝整次请求，SHALL NOT 删除关闭子句、拆分请求或提交可支持部分。

#### Scenario: 布局与样式混合请求整体拒绝
- **WHEN** 用户要求“把计算器放左边，并把背景改成蓝色”
- **THEN** 系统拒绝整次请求，布局与主题均保持不变
