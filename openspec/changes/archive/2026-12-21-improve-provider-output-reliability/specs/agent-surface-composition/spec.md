## MODIFIED Requirements

### Requirement: 模糊编排以可渲染的合规 DSL 为目标

确认具有编排目的且无关闭能力的 `allow/ambiguous_layout` SHALL 生成一份可通过既有 LayoutPlan、SurfaceSpec 和 Qt Validator/Renderer 的完整布局。系统 SHALL NOT 因位置或指代不清本身返回拒绝。只有模型不合规且无法从当前有效业务布局构造受控备用时，才按现有错误合同保留当前页面并引导用户重试。模型可在已注册组件和受控布局内选择合理解释；SHALL 返回额外的稳定成功提示 `notice.code=ambiguous_layout`，引导用户进一步指定位置、实例和方向。正常成功响应 `{"surface": ...}` SHALL 继续兼容。

#### Scenario: 模糊但合法计划成功提交

- **WHEN** 模型以 `allow/ambiguous_layout` 生成通过全部校验的 LayoutPlan
- **THEN** `/compose` 返回 HTTP 200 和完整 Surface，Qt 正常渲染；无需断言唯一的组件顺序、位置或比例即可通过模糊场景验收

#### Scenario: 模糊计划非法时使用安全的备用 DSL

- **WHEN** 模型元数据已验证为 `allow/ambiguous_layout`，但 `version/root` 在 DSL 校验或编译后的结果校验失败
- **THEN** Agent Service SHALL 仅在 current Surface 合法、至少包含一个已注册业务叶且能够构造经相同 Parser、Compiler、Validator 复核的备用 LayoutPlan 时返回完整可渲染 Surface 及 `notice.code=ambiguous_layout_fallback`；非法原计划不被应用，备用计划仅保留当前合法业务叶和布局关系，且报告原模型失败及备用计划逻辑。备用布局保留已有业务组件和语义关系

#### Scenario: 空业务 Surface 的非法模糊计划没有可用备用

- **WHEN** `allow/ambiguous_layout` 的模型计划因 DSL 或编译结果校验失败，且已验证的 current Surface 不含任何业务叶（包括空容器及嵌套空容器）
- **THEN** 服务端 SHALL 以该失败的既有错误码结束请求，记录 `empty_current_surface` 备用跳过原因，返回 HTTP 422，无目标 Surface、无合法备用通知、无第二次模型调用。前端显示中文可操作引导并保留最后有效页面；非法原计划不进入后续不受信任的编排。用户明确要求清空页面时通过校验的合法原计划仍可正常提交

#### Scenario: 所有可用路径均失败

- **WHEN** current Surface 无效、备用计划也未通过校验、Provider 无法可靠分类或 Qt Renderer 应用失败
- **THEN** 系统返回对应明确错误并显示中文可操作引导，保留最后有效页面；请求 SHALL NOT 因失败而应用未验证计划、自动恢复默认页面或伪造已满足请求的成功提示
