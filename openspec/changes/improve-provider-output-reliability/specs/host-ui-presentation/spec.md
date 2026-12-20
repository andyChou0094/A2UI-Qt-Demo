## MODIFIED Requirements

### Requirement: 模糊编排成功提示与兜底状态可辨识

CompositionClient SHALL 兼容仅含完整 `surface` 的正常成功响应，以及含合法 `surface` 与封闭 `notice.code` 的扩展成功响应。仅当 Renderer 成功应用整个 Surface 后 SHALL 显示普通成功或对应模糊布局提示；未知提示码、额外越权字段、非法 Surface 或渲染失败 SHALL 进入既有错误保护。可渲染备用计划 SHALL 提示系统复用当前合法业务布局，并引导用户明确需求。空业务布局无法形成有效备用时 SHALL 显示明确失败提示并引导指定具体已注册组件及布局方向。

#### Scenario: 模糊布局可正常渲染并提供建议

- **WHEN** CompositionClient 收到 HTTP 200、完整合法 Surface 和 `notice.code=ambiguous_layout`
- **THEN** Qt Validator/Renderer 正常校验与提交，HostShell 显示近似布局及可选明确描述建议，编排操作可继续

#### Scenario: 备用计划保留业务状态并明确提示

- **WHEN** CompositionClient 收到 HTTP 200、合法备用 Surface 和 `notice.code=ambiguous_layout_fallback`
- **THEN** Qt 原子应用安全目标，复用已有业务 QWidget 和状态，提示本次采用当前布局并可继续修改 Prompt

#### Scenario: 兜底响应本身非法时保留当前页面

- **WHEN** 备用 Surface 不满足 Qt 合同或 Renderer 暂存失败
- **THEN** HostShell 显示失败诊断，当前树、主题和业务状态保持不变，并恢复编排入口

#### Scenario: 空业务布局备用被跳过

- **WHEN** 当前 Surface 没有业务组件且模糊编排的原模型计划失败，CompositionClient 收到已有 HTTP 422 的结构化错误
- **THEN** HostShell SHALL 明确说明本次未生成可用布局，提示可使用 Calculator、CalculationHistory 等已注册组件及具体方向重试，保留最后有效 Surface 和主题，并恢复相关操作按钮；不显示编排成功提示
