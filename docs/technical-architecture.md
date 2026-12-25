# 技术架构

跟踪一次用户操作，先找到布局来源，再看提交入口。只改业务逻辑时可直接阅读[业务组件与数据归属](#业务组件与数据归属)。当前实现与主规格的差距见[开发状态](development-status.md)。

## 业务目标与架构

存量 QWidget 同时承载显示、内部布局、局部状态、信号槽与 Service 调用。项目将动态工作台组织与这些既有业务职责隔离，允许 Agent 重排和增删已批准的完整业务组件。开发者维护 Catalog、工厂和能力策略，Qt 自身继续管理业务对象与几何布局。

### 读代码前先区分三个概念

以“再加一个计算器”为例，**Catalog** 列出部署允许的组件类型和实例限制。**LayoutPlan** 表达保留哪些实例、在哪里新增一个计算器。**SurfaceSpec** 给出带确定 ID 的完整目标树，Qt 用它更新页面，导出文件和会话快照也使用这一格式。项目中提到的布局 DSL 指表达上述计划或布局的受限 JSON 格式。

### 从一次操作找到代码

| 用户操作 | Qt 发起位置 | Backend 处理 | 结果 |
|---|---|---|---|
| 输入“把计算器移到右侧” | [CompositionClient](../frontend/composition/CompositionClient.cpp) | [POST /compose](../backend/agent_service/router.py) 调用模型并校验意图，再编译 LayoutPlan | 完整布局、附提示的布局或拒绝 |
| 从市场添加、拖动或移除 | [LayoutPlanBuilder](../frontend/composition/LayoutPlanBuilder.cpp) | [POST /surface/compile](../backend/agent_service/compile_router.py) 校验并编译确定性计划 | 完整布局或拒绝，不调用模型 |
| 应用预设、导入文件或应用历史 | [HostShell](../frontend/app/HostShell.cpp) | [POST /surface/import](../backend/agent_service/surface_documents.py) 校验完整文档 | 提交既有快照，不生成新计划 |
| 继续会话 | [WorkspaceWindow](../frontend/app/WorkspaceWindow.cpp) | [个人接口](../backend/workspace/router.py) 取最后一轮，复核布局 | 成功后切换到独立工作台 |
| 确认告警、编辑计算备注 | 组件自己的 Service | [业务接口](../backend/business/) | 更新业务数据，不产生布局提交或会话轮次 |

同一工作台的异步布局候选都由 [WorkspaceController](../frontend/composition/WorkspaceController.cpp) 检查请求身份和版本，经 [SurfaceValidator](../frontend/composition/SurfaceValidator.cpp) 与 [SurfaceRenderer](../frontend/composition/SurfaceRenderer.cpp) 校验、暂存和提交。只有提交成功才替换当前有效布局。导出与只读预览不提交布局。

### 模块职责

| 模块 | 职责与实现位置 |
|---|---|
| HostShell / ComponentMarketPanel / CompositionClient / SurfaceCompileClient / WorkspaceController | Prompt、组件市场与预设、拖拽布局编辑、候选结果、唯一有效 Surface、布局版本、诊断与文档操作（`frontend/app/`、`frontend/composition/`） |
| WorkspaceWindow / PersonalDataClient | 可信登录、会话和收藏上下文、保存请求、独立工作台切换和只读预览（`frontend/app/`） |
| Backend 个人数据 | 本地账号、凭证、会话和轮次 API、独立 SQLite Repository（`backend/workspace/`，由 `backend/demo_app.py` 装配） |
| Backend Agent Service | 模型调用、元数据门控、计划校验、编译、确定性计划编译 API、服务端文档 API（`backend/agent_service/`） |
| Catalog / Policy / Schema | 共享的组件、能力和交换合同（`shared/catalog/`、`shared/protocol/`、`shared/schema/`） |
| Qt Validator / Renderer / Registry | 对目标独立校验，通过可信工厂构建候选树并提交（`frontend/composition/`、`frontend/component_registry/`） |
| Qt 业务模块 | 本地工具、计算、监测组件及各自 Service（`frontend/features/`） |
| Backend 业务模块 | 计算记录读写、SQLite 与模拟监测业务 API（`backend/business/`） |

体系借鉴 Catalog、声明式结构、稳定 ID 和原生 Renderer，决策依据见[外部布局模型调研](research/generative-ui-layout-comparison.md)与[ADR](adr/)。依赖与 ABI 见[工具链矩阵](toolchain-matrix.md)。

## 受控生成合同

### Catalog 与 Effective Catalog

[Component Catalog](../shared/catalog/component-catalog.json) 由启用 profile 和模块元数据生成。 `catalogVersion` 为 `0.2`，顶级字段 `modules`、`defaultPreset` 表示启用模块和默认布局。组件描述包含 `type`、`version`、`displayName`、`module`、`description`、`multiple`、`allowedDisplayFields` 和 `layoutHints`。 `type` 对应全局唯一 Qt 工厂键，`multiple` 约束实例数量。业务叶展示字段保持为空。

Backend 进程加载一次有效快照，模型、计划校验、Compiler、当前和目标 Surface 及文档校验共用该定义。Qt 从同一可信 Catalog 初始化 Validator 并验证实际注册类型。启动脚本通过摘要与启用模块确认两侧一致。携带 `X-A2UI-Catalog-Sha256` 的请求若摘要不匹配，服务端返回 409。Row/Column 为协议布局容器，零业务模块时合法空 Surface 仍能运行。

静态 target、模块注册、Factory/Adapter 与认证流程见[组件接入指南](widget-integration-guide.md)。

### Capability Policy 与统一意图元数据

[Capability Policy](../shared/protocol/composition-capabilities-v0.1.json) 规定注册动作及其启用状态。允许组件选择、增删、Row/Column 和受控几何属性。样式、行为、代码、外部数据与协议外布局为关闭能力。

LLM Adapter 将 Prompt、当前 Surface、Effective Catalog 和能力策略交给 Provider，一次生成五个同级字段 `decision`、`intentKind`、`capabilities`、`version`、`root`。系统 Prompt 使用完整 JSON 示例、节点职责和合法属性枚举约束输出。

| `intentKind` | 决策与能力约束 | 行为 |
|---|---|---|
| `layout` | `allow`，非空且全部启用 | 通过完整计划链路才可返回 Surface |
| `ambiguous_layout` | `allow`，非空且全部启用 | 合法计划成功时附 `ambiguous_layout` 提示 |
| `unsupported_capability` | `reject`，至少一个关闭能力 | `unsupported_capability`，纯协议外布局用 `unsupported_layout` |
| `unknown_component` | `reject`，空数组或全启用 | `unknown_component` |
| `non_layout` | `reject`，空数组 | `non_layout_request` |

元数据必须属于封闭枚举，能力 ID 唯一且已注册。已确认的关闭能力优先拒绝整个混合请求。拒绝类在计划解析前结束。无效 JSON、额外字段、元数据冲突或 Provider 无可靠响应时返回 `intent_uncertain`。详见[响应 Schema](../shared/schema/composition-response-v0.schema.json)和 [Adapter](../backend/agent_service/llm_adapter.py)。

Provider 复用本地配置，当前 DeepSeek 示例模型名为 `deepseek-flash`，Chat Completions 请求使用 JSON object。实际请求参数与响应模型身份的审计口径见[评测报告](verification-and-evaluation.md#provider-输出可靠性真实复验)。

### 并发与超时

[Agent 应用](../backend/agent_service/app.py)在生命周期内复用 `httpx2.AsyncClient`。每进程默认允许 4 个在途编排，连接池容量与准入上限一致。端点在事件循环中检查并占用名额，满载立即返回 HTTP 429 `composition_overloaded`，不调用模型或编译器。每次请求独立记录指标和模型响应，清理完成后释放名额。网络总期限覆盖分段接收。Qt 为每次编排发送 `X-A2UI-Composition-Token`，终止时调用 `POST /compose/{token}/cancel` 并中止本地等待；服务端按标识取消对应任务及其 Provider 调用、等待本地清理完成后释放名额，同时在客户端断开连接时取消对应任务。Provider 已经执行的远端推理不保证停止。

Qt 异步等待完整响应，等待期间控制台提供“终止编排”。一次布局操作期间，宿主锁定其他布局入口，业务组件仍能读写各自的数据；终止后恢复这些入口并保留最后有效布局。个人数据请求及业务轮询不计入模型准入数。参见[运行参数](ubuntu-runtime.md#provider-本地配置)和[并发测量](verification-and-evaluation.md#综合收益当前瓶颈与容量建议)。

### LayoutPlan：受限意图计划

允许响应中的 `version/root` 组成 LayoutPlan，版本固定为 `0.1`。它是递归节点树，由以下三类节点构成。

| `kind` | 必需字段 | 约束 |
|---|---|---|
| `layout` | `kind/type/children` | type 为 Row/Column，无 id，允许 gap/align/justify |
| `existing` | `kind/type/id` | 引用当前 Surface 中同 type 的业务叶，ID 不得重复引用 |
| `new` | `kind/type` | 新业务叶必须属于 Catalog，Compiler 分配最终 ID |

三类非根节点均允许整数 `weight`。计划最多 32 个节点、8 层深度，业务叶遵守 `multiple`。禁止任意业务参数、代码或样式字段。权威定义为 [LayoutPlan Schema](../shared/schema/layout-plan-v0.schema.json) 与[校验实现](../backend/agent_service/layout_plan.py)。

### SurfaceSpec：完整渲染目标

Compiler 输出 `version=0.1`、`surfaceId=main`、`root` ID 和平铺 `nodes`。所有节点具唯一 `id`、`type`，只有布局节点通过有序 `children` 引用子节点。非根业务叶可选填 `weight`。完整 Surface 可以独立校验与导入，不包含组件瞬时状态、业务数据或 Provider 配置。

Python 与 Qt Validator 均检查封闭字段、类型、实例数量、节点与深度限制，以及引用存在、ID 唯一、root 无父、其余节点单父、无环、全部可达。根节点无 weight。JSON Shape 与图约束共同保证 Renderer 所接收的目标是有限布局树。

详见 [SurfaceSpec Schema](../shared/schema/surface-spec-v0.schema.json)、[布局语义](../shared/protocol/layout-semantics.md)及[合同 Fixture](../shared/fixtures/surface-spec/)。

### 组件市场与手动布局编辑

Qt `ComponentCatalog` 保留同次加载的只读组件描述、布局提示与实例限制。组件市场直接消费该快照，按模块分组显示名称、类型、用途和可添加状态，不另行查询运行时元数据。单实例组件已存在时市场禁用重复添加并提示先移除。未启用或未注册类型不会出现在可用集合。预设索引为[本地可信资源](../shared/layout-presets/index.json)，每项映射到受信任 SurfaceSpec。市场在应用前校验资源与当前 Catalog，缺少类型时显示不可用原因。预设包含计算、工具、监测、混合、兼容和空白，应用时经 `/surface/import` 校验完整 Surface 与统一提交。

`LayoutPlanBuilder` 从当前有效 Surface 转换完整目标计划，保留容器属性、子项顺序及业务叶的 `existing` ID/type/weight。点击添加默认在空容器或根 Column 末尾追加新叶。非空根 Row 或根业务叶由外层 Column 包裹，原布局作为第一子项，新叶作为第二子项。新叶只携带授权的 `kind=new` 和 `type`。

`SurfaceCompileClient` 提交 `POST /surface/compile`，执行以下封闭合同。

| 项目 | 合同 |
|---|---|
| 请求 | `{currentSurface, plan}`，采用既有 Catalog 摘要请求头及两种 v0.1 DSL |
| 校验与编译 | 当前 Surface Validator → LayoutPlan Parser/Validator → `plan_capabilities` → SurfaceCompiler → 目标 Surface Validator |
| 所需能力 | `existing` 使用 `component.select`，新增或移除业务叶使用 `component.add-remove`，布局节点使用 `layout.row-column`，受控几何字段使用 `layout.gap-align-justify-weight` |
| 返回 | 完整 `{surface}` 或既有结构化错误。Catalog 摘要不一致返回 409，非法目标或关闭能力拒绝 |

该接口复用当前 Catalog 与 Policy，零 LLM 调用、零业务数据层访问。Compiler 分配新业务 ID，保留 `existing` 业务 ID。双语言 Surface→LayoutPlan 行为以[共享 Fixture](../shared/fixtures/layout-plan/from-surface/) 约束。

手动布局编辑由 HostShell 的显式“布局编辑”入口、宿主维护的拖拽把手和落点叠加层完成。拖动载荷限定为内部 MIME 中的 `new` 组件类型或 `existing` 业务组件身份，目标位置由当前有效布局的节点几何命中。拖动预览和取消不修改活动 QWidget 树或业务状态，释放后构造目标计划再编译。支持同容器排序、跨容器移动、边缘插入、正交 Row/Column 嵌套、追加和删除业务叶，不移动布局容器。取消、同位置释放或无效落点不提交。删除保留其他合法容器及属性，嵌套时按确定性规则把被包裹叶子的 `weight` 转移到新容器。实际提交、互斥与版本保护见下文。

当前未提供边缘拖拽缩放。主轴相对权重与自由像素尺寸的区别见[归档设计决策 9](../openspec/changes/archive/2026-12-23-add-component-market/design.md#9-组件边缘拖拽缩放暂不纳入本轮)。

## QWidget 几何布局与身份保护

### 布局字段与 Qt 映射

Row 对应 `QHBoxLayout`，Column 对应 `QVBoxLayout`，有序 children 决定主轴位置。嵌套容器表达多级布局。

| 属性 | 规则 |
|---|---|
| `gap` | `none/small/medium/large` 映射 0/4/8/16 逻辑像素，默认 medium，作用于直接子项间距 |
| `align` | `start/center/end/stretch` 控制交叉轴对齐，默认 stretch，保留原 QWidget 的 QSizePolicy |
| `justify` | `start/center/end/spaceBetween/spaceAround/spaceEvenly` 控制主轴剩余空间，默认 start |
| `weight` | 非根节点使用 0–10 整数，直接兄弟节点按相对伸展分配。存在正 weight 时父容器 justify 必须为 start |

Renderer 对无正 weight 的布局用 spacer 表达 justify，容器 margin 固定为 0。最终尺寸仍服从 QWidget 的 `sizeHint`、minimum/maximumSize、`QSizePolicy` 和嵌套约束。权重表达相对伸展意图。外层 `QScrollArea` 保证过大内容可达。

### 稳定 ID 编译与事务式 Reconciliation

Compiler 以确定性顺序遍历计划，复用已验证的 existing 业务 ID。新叶采用 type 对应前缀加未占用正整数，布局容器使用 `layout-N`。相同输入可重放为相同目标。

同一工作台内，Renderer 按 `(id,type)` 匹配活跃与目标业务叶。键相同即复用原 QWidget。新键在暂存阶段创建对象。同 ID 异类型时替换旧对象，提交成功后释放被替换或移除的对象。容器由 Renderer 管理，可重新构造。

提交分两阶段。先在独立暂存树中新建容器与新组件，复用位置使用占位项。工厂或构建失败时丢弃暂存树。完整暂存成功后迁入既有对象、切换活动树、释放旧容器并尽量恢复焦点。原组件内部输入、草稿、计时等随对象保留。布局事务与业务数据持久化各自负责自己的状态。

### 示例：计算器左、历史右，宽度 2:1

模型对该请求生成的允许计划部分可采用以下结构。

```json
{
  "version": "0.1",
  "root": {
    "kind": "layout", "type": "Row", "justify": "start",
    "children": [
      {"kind": "existing", "type": "Calculator", "id": "calculator-main", "weight": 2},
      {"kind": "existing", "type": "CalculationHistory", "id": "history-main", "weight": 1}
    ]
  }
}
```

Compiler 分配布局 ID，生成有序引用图 `layout-N → [calculator-main, history-main]`，保留两个业务 ID。Qt 复用两个对象，QHBoxLayout 设置 stretch 2:1。实际尺寸由组件自身几何约束决定。可导入样本见 [weighted-highlight.json](../shared/fixtures/surface-spec/valid/weighted-highlight.json)。

## 业务交互与失败保护

### 模糊编排及失败

只有被判定为 `ambiguous_layout` 的请求才允许备用布局。合法模型计划正常提交。若该类计划失败，Agent 校验当前 Surface。含注册业务叶时可由现有布局关系重建备用 LayoutPlan，经原 Parser、Compiler、Validator 复核后返回 `ambiguous_layout_fallback`。空业务布局（含嵌套空容器）跳过备用，记录 `fallbackSkipReason=empty_current_surface`，保留首失败错误码并返回 HTTP 422。合法清空页面的原计划仍可提交。

HTTP、模型、校验或暂存失败时活动 Surface 保持不变，HostShell 提示原因并恢复操作入口。每次编排最多一次模型调用。Qt 只在 Renderer 真正应用目标后显示成功或受控提示。页面主题由可信宿主维护。

### 工作台提交与文档

HostShell 从当前有效 Surface 取得编排基准。异步结果携带本地请求身份与基准布局版本，过期候选无法进入 GUI 线程的提交过程。手动编辑成功后下一次 AI 请求中的 `currentSurface` 会立即反映这次修改，即使用户尚未将布局保存到会话。

- 导入限 64 KiB 的 UTF-8 JSON。导出由 `POST /surface/export` 再次校验当前布局，Qt 通过 QSaveFile 原子写入。
- 初始布局及恢复默认由 Qt 读取启动配置指定的文档或[内置预设](../shared/layout-presets/)，直接走本地校验与提交。Backend 也可通过 `GET /surface/default` 返回当前默认文档。
- [诊断区](../frontend/app/HostShell.cpp)按操作保存最近 80 条记录，展示中文结果、提示码或错误码和原始诊断。诊断编号、布局版本与会话轮次各自独立。

### 个人工作台会话与布局持久化

正常启动采用访客工作台与可信默认 Surface。个人操作由可信宿主 `WorkspaceWindow` 协调，登录或注册成功保留当前工作台，初始无活动会话。登录失败时认证窗口保持打开并在窗口内显示统一提示，允许修改后重试；关闭等待中的窗口取消本次客户端认证请求，不进入半登录状态。首次有效 Prompt 或显式保存前异步创建并绑定会话。显式新建和删除当前会话都返回无活动会话的默认工作台。继续另一会话时先暂存新 HostShell 和 Registry，成功后才交换工作台，旧业务 Service 随旧实例释放。删除非活动会话不替换当前工作台。正常切换在待处理布局或保存请求结束后执行。凭证失效立即清除个人数据并恢复访客工作台。

[Demo 应用](../backend/demo_app.py)在启动时初始化个人数据仓库。注册和登录共用有限的密码处理资源，签发有期限的随机凭证。服务端在内存中保留凭证摘要、归属与有效期。个人接口经 Bearer 认证后按服务端身份约束所有查询和写入，退出撤销当前凭证，Backend 重启需重新登录。独立 Agent Service 和业务模块沿用原有合同，个人身份与轮次历史均不进入布局 DSL 或模型上下文。

| 存储表 | 主要字段 |
|---|---|
| `users` | ID、唯一账号名、密码哈希、创建时间 |
| `sessions` | ID（客户端创建请求 UUID）、所属用户、名称、创建及更新时间 |
| `turns` | ID（客户端保存请求 UUID）、会话、递增 sequence、input、source、完整 Surface JSON、创建时间 |

| 个人接口 | 用途 |
|---|---|
| `POST /api/auth/register` | 创建唯一账号并签发登录凭证 |
| `POST /api/auth/login` / `POST /api/auth/logout` | 签发和撤销登录凭证 |
| `GET /api/sessions?q=...` / `POST /api/sessions` | 查询个人会话及幂等创建 |
| `GET /api/sessions/{id}` / `DELETE /api/sessions/{id}` | 会话详情及有序轮次摘要、级联删除 |
| `GET /api/sessions/{id}/turns/{turnId}` | 单轮完整快照及输入 |
| `POST /api/sessions/{id}/turns` | 以 UUID 幂等追加合法快照 |
| `GET /api/favorites?q=...` / `POST /api/favorites` | 查询本人收藏摘要及以 UUID 幂等创建合法快照收藏 |
| `GET /api/favorites/{id}` / `DELETE /api/favorites/{id}` | 读取或删除本人收藏详情 |

轮次归属、序号分配、快照写入与会话更新时间在同一 SQLite 事务中提交。重复 UUID 和相同内容返回原结果，冲突内容拒绝，已删除会话的追加失败。快照新写入复用服务端 64 KiB 限制及 Effective Catalog 校验。读取当前工作台前再次经服务端和 Qt 校验。

布局应用与持久化状态相互独立。首次编排失败时，已经创建的会话可为空，失败请求不追加轮次。AI 产生的候选经 WorkspaceController 实际应用后，宿主捕获原始 Prompt 和当前有效 Surface 并保存，合法近似和备用布局也遵循该流程。手动布局变更只更新当前 Surface，显式保存追加输入为“用户手动布局”的完整快照。保存失败时页面继续运行，保持原保存 UUID、输入和快照供重试，放弃后仍有未保存变化。离开活动会话时可选择保存、放弃或取消。重启后需重新登录并选择会话。“继续”恢复最后一轮已保存快照，零轮次使用可信默认布局，目标不可用时保留当前工作台。

历史与收藏读取都和活动会话归属独立。右侧预览采用独立 Renderer 和只注册只读卡片的 Registry，复用 Row/Column 几何和属性，按布局遍历顺序为同类卡片编号，避免创建业务 QWidget 及 Service 消费者。标题、来源、关闭入口、独立滚动区和底部应用按钮分组呈现；切换记录时先清空内容并禁用应用，只接受当前请求的结果。关闭预览仅释放独立容器。显式应用通过文档 API、布局版本和 WorkspaceController 提交，来源分别标为“历史布局”或“收藏”，保持当前活动会话，随后按手动保存规则写库。收藏操作创建或删除本人快照，不创建会话、不追加历史、不调用模型。请求上下文失效时取消或忽略旧个人请求，原工作台的布局客户端随宿主释放。

## 业务组件与数据归属

| 数据 | 存放位置 | 何时保留或重置 |
|---|---|---|
| 当前布局、来源和版本 | Qt 工作台 | 成功提交更新，独立工作台重新建立版本 |
| 会话、输入和布局快照 | `workspace.sqlite3` | 按登录用户持久化。删除会话同时删除所属轮次 |
| 个人布局收藏 | `workspace.sqlite3` 的 `favorites` 表 | 按登录用户持久化，与源会话独立。删除收藏不影响已应用布局或其他收藏 |
| 计算表达式、结果、备注 | `calculations.sqlite3` | 同一后端的业务数据，切换账号或恢复布局不会回滚记录 |
| 温湿度、趋势及告警 | 监测 Backend 进程 | 客户端共享服务端数据。后端重启后重新模拟 |
| 输入、草稿、指标选择 | QWidget 或工作台内的业务上下文 | 同一实例重排可保留。切换工作台或销毁实例后不能从布局文件恢复 |

### 计算记录

[Calculator](../frontend/features/calculation/CalculationWidgets.cpp) 在本地执行四则运算，除零等错误不入库。成功后通过 `POST /api/calculations` 保存表达式和结果。写入失败时仍显示计算值及失败状态。历史组件通过同一路径的 GET 读取最近 50 条，按记录 ID 执行 PATCH 修改备注和 DELETE 删除记录。统计组件读取 `GET /api/calculations/summary`。

历史与统计在创建时查询，随后每 2 秒轮询。[CalculationService](../frontend/features/calculation/CalculationService.cpp) 合并同一工作台相同 URL 的在途读请求，写反馈按请求和记录归属。各工作台有独立 Service，多工作台同步查询是已观察到的[性能瓶颈](verification-and-evaluation.md#当前性能瓶颈)。

### 本地工具

[Clock 和 NotePad](../frontend/features/local_tools/LocalToolWidgets.cpp) 不依赖业务 API。时钟按秒更新本地时间与日期，笔记使用每个实例自己的编辑器。调整位置时对象可复用，导出或手动保存只记录布局。

### 环境监测

[模拟器](../backend/business/monitoring/service.py)每 1–4 秒为三个点连续采样温湿度，固定规则为温度 ≥ 30 °C 高温、≤ 18 °C 低温、湿度 ≥ 75% 高湿、≤ 40% 低湿。每个监测点按指标和方向独立跟踪活动事件：首次越限生成 ID，持续超限不重复，首次恢复正常时写入恢复时间，恢复后再次越限使用新 ID。读数先确定再判断阈值，历史按触发顺序最多保留 50 条；满载时优先淘汰最早已确认记录，全部待确认时淘汰最早记录，活动标记与历史淘汰相互独立。阈值、触发依据、恢复时间和确认状态随快照与确认响应返回。

[MonitoringService](../frontend/features/monitoring/MonitoringService.cpp) 有消费者时每 2 秒共享一次 `GET /api/monitoring/snapshot` 轮询，同一时刻至多一条查询在途。快照先校验阈值、读数、时间顺序、告警依据、恢复时间和数据源；非法或乱序结果不覆盖最后有效状态。确认使用 `POST /api/monitoring/alarms/{id}/acknowledge`，附带发起时的数据源标识并绑定告警 ID。按 `instanceId` 区分服务重启，`revision` 用于拒绝旧结果；最后一个消费者移除后停止轮询。

[五类监测组件](../frontend/features/monitoring/MonitoringRegistration.cpp)共享选择上下文和单个轮询服务。选点、选告警和点击异常指标都在缓存内解析点、指标和告警，主动定位与快照刷新分开；单个趋势图跟随主动定位切换指标，多趋势图保留各自选择。告警列表按当前点或全部点、待确认筛选，按 ID 更新行并保留首个可见记录；监测点和概览始终按点统计。详情分开展示触发依据、当前读数、恢复时间和确认状态，确认中禁用重复操作。

## 当前边界

编排只控制单一 `main` Surface 的组件和布局。Grid、Dock、Splitter、响应式断点、自由像素尺寸、业务 Action、脚本和任意 QSS 均未开放。宿主自己的分隔条、滚动区和主题由 Qt 实现。真实存量组件需按[接入认证矩阵](widget-integration-guide.md#5-接入认证矩阵)复核。
