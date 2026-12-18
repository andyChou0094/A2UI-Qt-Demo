## MODIFIED Requirements

### Requirement: HostShell 展示统一编排错误并保护当前页面

HostShell SHALL 识别 `unsupported_capability`、`unsupported_layout` 和 `intent_uncertain`，显示稳定的中文诊断，并保留当前 Surface、业务 QWidget 和宿主主题。HostShell SHALL NOT 根据模型自由文本自动改写 Prompt、调用 Renderer 或提交部分结果。

#### Scenario: 不支持能力不会改变页面

- **WHEN** CompositionClient 收到 `unsupported_capability` 或 `unsupported_layout`
- **THEN** HostShell 显示对应中文提示，当前 Surface、业务 QWidget 和宿主主题保持不变

#### Scenario: 统一模型不确定时提示用户改写

- **WHEN** CompositionClient 收到 `intent_uncertain` 和 `reason=intent.uncertain`
- **THEN** HostShell 说明请求无法可靠转换为受控布局、提示用户改写为已注册组件与 Row/Column/宽度比例请求，并保持页面不变

#### Scenario: 失败后合法请求可以继续

- **WHEN** 用户在失败提示后重新提交合法的 Row/Column 或宽度比例请求
- **THEN** 编排按钮恢复可用，新的统一调用可以继续经过既有校验并成功提交
