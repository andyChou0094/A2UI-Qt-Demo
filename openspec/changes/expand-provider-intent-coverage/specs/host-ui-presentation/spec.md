## MODIFIED Requirements

### Requirement: HostShell 展示统一编排错误并保护当前页面

HostShell SHALL 识别 `unsupported_capability`、`unsupported_layout`、`unknown_component`、`non_layout_request`、`intent_uncertain`、既有 LayoutPlan 及最终 Surface 错误，显示稳定的中文诊断，并保留当前 Surface、业务 QWidget 和宿主主题。HostShell SHALL NOT 根据模型自由文本自动改写 Prompt、调用 Renderer 或提交部分结果。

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

## ADDED Requirements

### Requirement: 模糊编排成功提示与兜底状态可辨识

CompositionClient SHALL 兼容仅含完整 `surface` 的正常成功响应，以及含合法 `surface` 与封闭 `notice.code` 的扩展成功响应。仅当 Renderer 成功应用整个 Surface 后 SHALL 显示普通成功或对应模糊布局提示；未知提示码、额外越权字段、非法 Surface 或渲染失败 SHALL 进入既有错误保护。可渲染备用计划 SHALL 提示系统已保留当前合法布局并引导用户明确需求，不能宣称具体意图已实现，也不能显示为拒绝模糊请求。

#### Scenario: 模糊布局可正常渲染并提供建议

- **WHEN** CompositionClient 收到 HTTP 200、完整合法 Surface 和 `notice.code=ambiguous_layout`
- **THEN** Qt Validator/Renderer 正常校验与提交，HostShell 显示近似布局及可选明确描述建议，编排操作可继续

#### Scenario: 备用计划保留业务状态并明确提示

- **WHEN** CompositionClient 收到 HTTP 200、合法备用 Surface 和 `notice.code=ambiguous_layout_fallback`
- **THEN** Qt 原子应用安全目标，复用已有业务 QWidget 和状态，提示本次采用当前布局并可继续修改 Prompt

#### Scenario: 兜底响应本身非法时保留当前页面

- **WHEN** 备用 Surface 不满足 Qt 合同或 Renderer 暂存失败
- **THEN** HostShell 显示失败诊断，当前树、主题和业务状态保持不变，并恢复编排入口
