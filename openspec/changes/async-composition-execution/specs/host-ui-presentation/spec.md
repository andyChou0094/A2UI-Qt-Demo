## MODIFIED Requirements

### Requirement: HostShell 展示统一编排错误并保护当前页面

HostShell SHALL 识别 `unsupported_capability`、`unsupported_layout`、`unknown_component`、`non_layout_request`、`intent_uncertain`、`composition_overloaded`、既有 LayoutPlan 及最终 Surface 错误，显示稳定的中文诊断，并保留当前 Surface、业务 QWidget 和宿主主题。HostShell SHALL NOT 根据模型自由文本自动改写 Prompt、调用 Renderer 或提交部分结果。编排请求等待时 SHALL 保留现有工作台布局操作互斥，并允许已显示业务组件继续交互和独立刷新、写入；终态失败或超时后恢复布局操作。

#### Scenario: 不支持能力不会改变页面

- **WHEN** CompositionClient 收到 `unsupported_capability` 或 `unsupported_layout`
- **THEN** HostShell 显示对应中文能力限制，当前 Surface、业务 QWidget 和主题保持不变

#### Scenario: 未注册组件提示用户选择可用组件

- **WHEN** CompositionClient 收到 `unknown_component`
- **THEN** HostShell 提示请求包含未注册组件，并引导用户使用实际可用组件，页面不变、编排入口恢复可用

#### Scenario: 闲聊引导至编排用途

- **WHEN** CompositionClient 收到 `non_layout_request`
- **THEN** HostShell 提示本入口支持调整已注册组件的排列、增删和布局，页面保持原样，不显示编排成功

#### Scenario: 统一模型不确定时提示用户改写

- **WHEN** CompositionClient 收到 `intent_uncertain`、`invalid_layout_plan` 或其他无法安全生成布局的错误
- **THEN** HostShell 明确说明本次未应用新页面，给出使用已注册组件、具体方向或比例的建议，并保留原页面与诊断错误码

#### Scenario: 失败后合法请求可以继续

- **WHEN** 用户在任一失败提示后重新提交合法的 Row/Column 或宽度比例请求
- **THEN** 编排及文档操作恢复可用，新的统一调用可通过既有校验并成功提交

#### Scenario: 等待模型期间业务组件继续使用
- **WHEN** 工作台发起一个长耗时编排请求且尚未收到终态回复
- **THEN** 宿主保持可辨识等待反馈、已显示组件输入与独立业务操作可用；布局操作处于既有互斥状态，当前 Surface 在合法候选实际提交前保持有效

#### Scenario: 本地服务繁忙或等待超时
- **WHEN** CompositionClient 收到 `composition_overloaded` 或本次 HTTP 等待超时
- **THEN** 宿主显示对应中文提示和可以稍后重试的反馈，保留最后有效页面与业务状态并恢复编排、组件市场和文档操作入口；迟到候选不得覆盖后续有效布局
