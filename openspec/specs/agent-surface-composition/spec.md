# agent-surface-composition Specification

## Purpose

定义 Agent Service 将自然语言意图安全、确定性地编译为完整目标 SurfaceSpec 的职责边界。

## Requirements

### Requirement: 编排 HTTP 合同
Agent Service SHALL 提供 `POST /compose`，接收用户自然语言指令和当前 Surface 上下文，并返回一个完整且经过校验的目标 SurfaceSpec，或结构化诊断错误。现有请求体、Catalog 摘要检查、成功响应及业务拒绝合同保持兼容。服务端本地编排容量已满时 SHALL 返回 HTTP 429 和结构化错误 `composition_overloaded`，该次请求不产生可提交 Surface，且 Provider 调用为零。Provider 网络错误或模型响应不确定时继续按既有模型失败合同处理。编排请求可携带客户端生成的 `X-A2UI-Composition-Token` 请求标识。客户端 SHALL 可通过 `POST /compose/{token}/cancel` 请求终止在途编排；服务端 SHALL 按标识取消对应任务及其 Provider 调用、等待本地清理完成并释放容量。客户端在 Provider 调用或后续校验完成前断开连接时，服务端 SHALL 同样取消对应任务，且不产生可提交 Surface 或成功响应。缺少标识的旧客户端保持兼容；取消请求未命中任务时 SHALL 明确返回未取消。

#### Scenario: 成功编排返回完整目标
- **WHEN** Prompt 与当前 Surface 产生有效编排结果
- **THEN** 响应包含完整的 `main` SurfaceSpec，而不是命令式或局部 UI 变更

#### Scenario: 本地编排资源用满
- **WHEN** 合法编排请求到达时实际在途编排已达到服务端配置的容量上限
- **THEN** `/compose` 在任一既有慢任务完成前即可返回 HTTP 429，响应包含 `error.code=composition_overloaded` 及可读诊断，该请求不进入 Provider、Parser、Compiler 或 Renderer

#### Scenario: Provider 本身返回错误或超时
- **WHEN** 一个已接纳的请求遇到供应商 HTTP 429、5xx、网络超时或无法可靠解析的响应
- **THEN** 仍按既有 HTTP 422 `intent_uncertain` 等适用错误合同返回，不将供应商失败与本地准入过载混淆，不生成可提交 Surface

#### Scenario: 显式终止编排
- **WHEN** 一个已接纳的编排请求仍在等待 Provider 或后续校验，客户端使用请求标识调用取消接口
- **THEN** 服务端取消该任务及 Provider 调用，等待本地清理完成，释放本地编排容量并记录取消，不生成可提交 Surface

#### Scenario: 客户端断开终止编排
- **WHEN** 一个已接纳的编排请求在等待 Provider 或后续校验期间客户端断开连接
- **THEN** 服务端取消该任务及 Provider 调用，释放本地编排容量并记录取消，不生成或返回可提交 Surface

### Requirement: LLM 只能输出受限 LayoutPlan
LLM SHALL 接收 Effective Catalog、当前 Surface 与 Capability Policy，并在统一响应中输出意图元数据及只能引用既有业务叶子、申请新的 Catalog 实例以及描述递归 Row/Column 层级与允许布局意图的 LayoutPlan；LLM SHALL NOT 分配最终组件 ID，或生成可执行行为、业务请求、数据绑定和任意样式。

#### Scenario: 新增同类型实例时不由模型分配最终 ID
- **WHEN** 用户要求添加第二个 Calculator
- **THEN** LLM 的 LayoutPlan 表达新增 Calculator 的意图，最终独立 ID 由 Surface Compiler 分配

### Requirement: 不可表达布局返回明确诊断
当用户请求 Grid、跨行列、重叠、wrap、Splitter、Dock 或响应式断点等 SurfaceSpec v0 无法表达的布局时，Agent Service SHALL 在统一意图元数据门控或既有 LayoutPlan Validator 首次确定阶段返回错误码 `unsupported_layout` 和可读诊断，SHALL NOT 生成近似可提交 SurfaceSpec。关闭布局与非布局关闭能力混合时 SHALL 整体返回 `unsupported_capability`。

#### Scenario: Grid 跨列请求不被近似
- **WHEN** 用户要求 CalculationHistory 跨越网格两列
- **THEN** `/compose` 返回 `unsupported_layout`，且 Qt 客户端保留最后一个有效 Surface

### Requirement: Surface Compiler 拥有稳定身份
确定性的 Surface Compiler SHALL 解析既有实例引用、执行 Catalog 多实例规则、为新实例分配 ID、复用符合条件的既有 ID，并生成最终有序 SurfaceSpec 邻接表。

#### Scenario: 未变化内容保留 ID
- **WHEN** LayoutPlan 重排一个逻辑上未变化的 NotePad
- **THEN** Surface Compiler 在新的图位置输出该 NotePad 的既有 ID

### Requirement: Fixture 与 LLM 共用编译链路
LayoutPlan Fixture 与 LLM 生成的 LayoutPlan SHALL 经过同一个 Surface Compiler；每个编译出的 SurfaceSpec SHALL 经过同一个服务端 Validator 后才可返回。

#### Scenario: Fixture 独立验证 Compiler
- **WHEN** LLM 集成不可用
- **THEN** 确定性 LayoutPlan Fixture 仍可验证稳定 ID、同类型多实例、校验及完整 SurfaceSpec 生成

### Requirement: 编排 API 与业务 API 隔离
即使运行在同一个 FastAPI 进程中，编排端点与 SQLite-backed Mock Calculation Business API 及其他已装配业务模块（包括监测）也 SHALL 使用相互独立的模块、Router、客户端及数据访问依赖。Agent Service SHALL 根据已启用组件的有效 Catalog 编排布局，`/compose` SHALL NOT 导入或调用任何具体业务模块数据访问层或处理业务操作。

#### Scenario: 编排链路没有计算记录请求权限
- **WHEN** `/compose` 处理任意 Prompt
- **THEN** 它既不生成也不执行 `/api/calculations*` endpoint、HTTP method 或 request body

#### Scenario: 监测业务操作不由编排执行
- **WHEN** 自然语言要求确认告警、改变监测数据或执行未开放业务 Action
- **THEN** 按既有能力门控拒绝，编排服务不执行监测业务写入或查询数据层

### Requirement: `/compose` 先校验统一意图元数据再解析原 LayoutPlan

Agent Service SHALL 在最多一次 LLM 调用中获取原 LayoutPlan 及顶层 `decision`、`intentKind`、`capabilities` 元数据。服务端 SHALL 先校验意图类别、决策和 Capability Policy。只有允许的明确或模糊布局且能力全部启用时才剥离元数据进入既有 LayoutPlan Parser、SurfaceCompiler 和 Renderer 合同。禁止独立 Intent Classifier 或第二次模型调用。

#### Scenario: 合法宽度比例请求继续既有编排链路

- **WHEN** 用户请求“调整第一行计算器和计算历史组件宽度比 2:1”，统一响应为合法 `allow/layout` 并包含启用布局能力及合法原 plan
- **THEN** `/compose` 提取原 LayoutPlan，经过 Parser—Compiler—Validator 返回完整有效 Surface，保留对应业务 ID 与权重比例

#### Scenario: 关闭能力在 LayoutPlan 解析前被拒绝

- **WHEN** 统一响应为合法拒绝并包含关闭的 `appearance.style`、`behavior.action`、`code.modify` 或 `data.request`
- **THEN** `/compose` 返回 HTTP 422、`unsupported_capability`、`stage=intent`，Parser、Compiler、Renderer 调用为 0

#### Scenario: 协议外布局保持兼容错误映射

- **WHEN** 统一响应为合法拒绝且所含关闭能力仅为 Grid、Dock、Splitter、Wrap、Overlay 或 Responsive
- **THEN** `/compose` 返回 HTTP 422、`unsupported_layout`、`stage=intent`，无可提交 Surface

#### Scenario: 未注册组件和非编排请求得到明确拒绝

- **WHEN** 统一响应为合法 `reject/unknown_component` 或 `reject/non_layout`
- **THEN** `/compose` 分别返回 HTTP 422、`unknown_component` 或 `non_layout_request`，`stage=intent`，给出稳定 reason 与引导诊断，无 Surface、无下游调用，无部分提交

### Requirement: 统一响应失败保持页面状态原子性

模型超时、无效元数据、未知能力、决策与策略矛盾 SHALL 在 Parser 前结束请求。合法拒绝响应 SHALL 使用对应类别错误并忽略 root。正常明确允许响应的非法 `version/root` SHALL 使用既有 `invalid_layout_plan` 或 `unsupported_layout` 错误，非法 plan 不进入 Compiler 或 Renderer。模糊允许响应的非法 plan 只允许进入另一个经独立校验的确定性备用计划流程。任何最终失败 SHALL 保留最后有效 Surface、业务 QWidget 状态与宿主主题。

#### Scenario: 统一模型不确定时下游调用为零

- **WHEN** 一次模型调用返回缺失字段、非法能力或 `allow` 携带关闭能力
- **THEN** `/compose` 返回 `intent_uncertain`、`stage=intent`、`reason=intent.uncertain`、`retryable=true`，Parser、Compiler、Renderer 调用为 0

#### Scenario: 拒绝响应携带非空 root 时保留关闭能力错误

- **WHEN** 一次模型调用返回合法拒绝和非空 root
- **THEN** 服务端使用对应拒绝类别的稳定错误码，不解析 root、不产生 Surface

#### Scenario: 允许响应的非法 LayoutPlan 使用既有错误

- **WHEN** 响应为合法 `allow/layout` 但原计划字段、Catalog 组件或 existing ID 校验不通过
- **THEN** `/compose` 返回既有 LayoutPlan 错误，非法计划只进入 Parser 校验、不调用 Compiler/Renderer，用户可以修改请求后重试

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

### Requirement: 编排链路使用同一有效 Catalog
一次 `/compose` 请求 SHALL 使用可信应用装配提供的同一有效 Catalog 定义，供模型识别、LayoutPlan 校验、稳定 ID 编译、SurfaceSpec 校验及受控备用计划共同使用。文档导入、导出和默认校验 SHALL 使用当前有效 Catalog。拒绝未注册类型的引导与实际可用组件相符。

#### Scenario: 单模块环境请求其他模块组件
- **WHEN** 编排服务仅启用监测模块，模型请求创建未启用的计算组件
- **THEN** 该请求按同一有效 Catalog 被模型门控或后续类型校验拒绝，错误引导反映实际可用模块组件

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
