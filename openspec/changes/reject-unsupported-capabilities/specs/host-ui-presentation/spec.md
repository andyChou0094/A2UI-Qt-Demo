## ADDED Requirements

### Requirement: HostShell 展示关闭能力诊断并保持可恢复
HostShell SHALL 识别 `unsupported_capability`，显示自然、明确的中文说明，指出当前只支持已注册组件的受控排列组合、请求的能力暂不支持且界面未更改。HostShell SHALL 保留后端稳定错误码和原始诊断，并 SHALL NOT 调用 Renderer、修改宿主主题或自动改写 Prompt。

#### Scenario: 样式请求失败后页面和主题不变
- **WHEN** CompositionClient 收到 `unsupported_capability` 和 `reason=appearance.style`
- **THEN** HostShell 显示不支持颜色、字体或 QSS 的中文说明，活动 Surface、业务 QWidget 状态和宿主主题保持不变

#### Scenario: 能力错误后可以继续合法编排
- **WHEN** 一次关闭能力请求失败后用户提交合法的 Row/Column 编排请求
- **THEN** 编排按钮和文档操作恢复可用，合法请求可以继续经过校验并成功提交
