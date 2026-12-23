# 技术架构

更新日期：2026-12-23

## 业务目标与架构

存量 QWidget 同时承载显示、内部布局、局部状态、信号槽与 Service 调用。项目将动态工作台组织与这些既有业务职责隔离，允许 Agent 重排和增删已批准的完整业务组件。开发者维护 Catalog、工厂和能力策略，Qt 自身继续管理业务对象与几何布局。

```text
AI Prompt + 当前 Surface                 组件市场添加 / 手动编辑
       │ POST /compose                     │ LayoutPlanBuilder
       │                                   │ POST /surface/compile
       ▼                                   ▼
LLM Adapter → 意图元数据门控            从计划推导所需能力
       └───────────┬─────────────────────┘
                   ▼
    Effective Catalog / Capability Policy
    LayoutPlan 校验 → Surface Compiler → SurfaceSpec 校验
                   │ 完整候选 Surface
                   ▼
         WorkspaceController ← 文档校验 / 可信默认布局
                   ▼
         Qt Validator → Renderer / Reconciliation
                   ▼
         WidgetRegistry → 已装配业务 QWidget
```

| 模块 | 职责与实现位置 |
|---|---|
| HostShell / ComponentMarketPanel / CompositionClient / SurfaceCompileClient / WorkspaceController | Prompt、组件市场与预设、拖拽布局编辑、候选结果、唯一有效 Surface、布局版本、诊断与文档操作（`frontend/app/`、`frontend/composition/`） |
| Backend Agent Service | 模型调用、元数据门控、计划校验、编译、确定性计划编译 API、服务端文档 API（`backend/agent_service/`） |
| Catalog / Policy / Schema | 共享的组件、能力和交换合同（`shared/catalog/`、`shared/protocol/`、`shared/schema/`） |
| Qt Validator / Renderer / Registry | 对目标独立校验，通过可信工厂构建候选树并提交（`frontend/composition/`、`frontend/component_registry/`） |
| Qt 业务模块 | 本地工具、计算、监测组件及各自 Service（`frontend/features/`） |
| Backend 业务模块 | 原计算 CRUD/SQLite 与模拟监测业务 API（`backend/business/`） |

体系借鉴 Catalog、声明式结构、稳定 ID 和原生 Renderer，决策依据见[外部布局模型调研](research/generative-ui-layout-comparison.md)与[ADR](adr/)。依赖与 ABI 见[工具链矩阵](toolchain-matrix.md)。

## 受控生成合同

### Catalog 与 Effective Catalog

[Component Catalog](../shared/catalog/component-catalog.json) 由启用 profile 和模块元数据生成。 `catalogVersion` 为 `0.2`，顶级字段 `modules`、`defaultPreset` 表示启用模块和默认布局。组件描述包含 `type`、`version`、`displayName`、`module`、`description`、`multiple`、`allowedDisplayFields` 和 `layoutHints`。 `type` 对应全局唯一 Qt 工厂键，`multiple` 约束实例数量。业务叶展示字段保持为空。

Backend 进程加载一次有效快照，模型、计划校验、Compiler、当前和目标 Surface 及文档校验共用该定义。Qt 从同一可信 Catalog 初始化 Validator 并验证实际注册类型。启动脚本通过摘要与启用模块确认两侧一致；编排和文档请求携带当前 Catalog 摘要。Row/Column 为协议布局容器，零业务模块时合法空 Surface 仍能运行。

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

`/compose` 使用 FastAPI 协程端点和应用生命周期内复用的 `httpx2.AsyncClient`。每进程默认最多 4 个实际在途编排，连接池与容量一致；准入在事件循环内无挂起地判断并计数。容量用满返回 HTTP 429 `composition_overloaded`，零 Provider 及编译调用。网络请求由既有 Provider 超时配置约束总期限，即使持续收到分段数据也会结束等待。模型调用及下游处理清理完成后释放容量。计算、监测、确定性编译和文档操作使用各自现有机制。CompositionMetrics 和 Provider 回包记录由本次请求独立持有，测试通过注入观察回调获取。配置与实验依据见[运行细节](ubuntu-runtime.md#provider-本地配置)和[并发评测](verification-and-evaluation.md#异步编排与并发模拟验收2026-12-23)。

### LayoutPlan：受限意图计划

允许响应中的 `version/root` 组成 LayoutPlan，版本固定为 `0.1`。它是递归节点树，由以下三类节点构成。

| `kind` | 必需字段 | 约束 |
|---|---|---|
| `layout` | `kind/type/children` | type 为 Row/Column，无 id，允许 gap/align/justify |
| `existing` | `kind/type/id` | 引用当前 Surface 中同 type 的业务叶，ID 不得重复引用 |
| `new` | `kind/type` | 新业务叶必须属于 Catalog，Compiler 分配最终 ID |

三类非根节点均允许整数 `weight`。计划最多 32 个节点、8 层深度，业务叶遵守 `multiple`。禁止任意业务参数、代码或样式字段。权威定义为 [LayoutPlan Schema](../shared/schema/layout-plan-v0.schema.json) 与[校验实现](../backend/agent_service/layout_plan.py)。

### SurfaceSpec：完整渲染目标

Compiler 输出 `version=0.1`、`surfaceId=main`、`root` ID 和平铺 `nodes`。所有节点具唯一 `id`、`type`，只有布局节点通过有序 `children` 引用子节点。业务叶携带受控 weight。完整 Surface 可以独立校验与导入，不包含组件瞬时状态、业务数据或 Provider 配置。

Python 与 Qt Validator 均检查封闭字段、类型、实例数量、节点与深度限制，以及引用存在、ID 唯一、root 无父、其余节点单父、无环、全部可达。根节点无 weight。JSON Shape 与图约束共同保证 Renderer 所接收的目标是有限布局树。

详见 [SurfaceSpec Schema](../shared/schema/surface-spec-v0.schema.json)、[布局语义](../shared/protocol/layout-semantics.md)及[合同 Fixture](../shared/fixtures/surface-spec/)。

### 组件市场与手动布局编辑

Qt `ComponentCatalog` 保留同次加载的只读组件描述、布局提示与实例限制；组件市场直接消费该快照，按模块分组显示名称、类型、用途和可添加状态，不另行查询运行时元数据。单实例组件已存在时市场禁用重复添加并提示先移除；未启用或未注册类型不会出现在可用集合。预设索引为[本地可信资源](../shared/layout-presets/index.json)，每项映射到受信任 SurfaceSpec；市场在应用前校验资源与当前 Catalog，缺少类型时显示不可用原因。预设包含计算、工具、监测、混合、兼容和空白，应用时经 `/surface/import` 校验完整 Surface 与统一提交。

`LayoutPlanBuilder` 从当前有效 Surface 转换完整目标计划，保留容器属性、子项顺序及业务叶的 `existing` ID/type/weight。点击添加默认在空容器或根 Column 末尾追加新叶；非空根 Row 或根业务叶由外层 Column 包裹，原布局作为第一子项，新叶作为第二子项。新叶只携带授权的 `kind=new` 和 `type`。

`SurfaceCompileClient` 提交 `POST /surface/compile`，执行以下封闭合同。

| 项目 | 合同 |
|---|---|
| 请求 | `{currentSurface, plan}`，采用既有 Catalog 摘要请求头及两种 v0.1 DSL |
| 校验与编译 | 当前 Surface Validator → LayoutPlan Parser/Validator → `plan_capabilities` → SurfaceCompiler → 目标 Surface Validator |
| 所需能力 | `existing` 使用 `component.select`，新增或移除业务叶使用 `component.add-remove`，布局节点使用 `layout.row-column`，受控几何字段使用 `layout.gap-align-justify-weight` |
| 返回 | 完整 `{surface}` 或既有结构化错误；Catalog 摘要不一致返回 409，非法目标或关闭能力拒绝 |

该接口复用当前 Catalog 与 Policy，零 LLM 调用、零业务数据层访问。Compiler 分配新业务 ID，保留 `existing` 业务 ID。双语言 Surface→LayoutPlan 行为以[共享 Fixture](../shared/fixtures/layout-plan/from-surface/) 约束。

手动布局编辑由 HostShell 的显式“布局编辑”入口、宿主维护的拖拽把手和落点叠加层完成。拖动载荷限定为内部 MIME 中的 `new` 组件类型或 `existing` 业务组件身份，目标位置由当前有效布局的节点几何命中；拖动预览和取消不修改活动 QWidget 树或业务状态，释放后构造目标计划再编译。支持同容器排序、跨容器移动、边缘插入、正交 Row/Column 嵌套、追加和删除业务叶，不移动布局容器。取消、同位置释放或无效落点不提交；删除保留其他合法容器及属性，嵌套时按确定性规则把被包裹叶子的 `weight` 转移到新容器。实际提交、互斥与版本保护见下文。

组件边缘拖拽缩放不在当前 SurfaceSpec v0.1 表达范围内：DSL 没有像素尺寸字段，`weight` 仅控制 Row/Column 主轴相对伸展，跨轴尺寸和自由尺寸需扩展协议并逐类认证真实 QWidget 的尺寸策略；相对权重调整的可行性及限制见[归档设计决策 9](../openspec/changes/archive/2026-12-23-add-component-market/design.md#9-组件边缘拖拽缩放暂不纳入本轮)，后续按明确业务需要评估。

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

Renderer 按 `(id,type)` 匹配活跃与目标业务叶。键相同即复用原 QWidget。新键创建、同 ID 异类型替换、移除的叶子在成功提交后销毁。容器由 Renderer 管理，可重新构造。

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

可信模糊意图的合法模型计划正常提交。原计划失败时，Agent 校验当前 Surface。含注册业务叶时可由现有布局关系重建备用 LayoutPlan，经原 Parser、Compiler、Validator 复核后返回 `ambiguous_layout_fallback`。空业务布局（含嵌套空容器）跳过备用，记录 `fallbackSkipReason=empty_current_surface`，保留首失败错误码并返回 HTTP 422。合法清空页面的原计划仍可提交。

HTTP、模型、校验或暂存失败时活动 Surface 保持不变，HostShell 提示原因并恢复操作入口。每次编排最多一次模型调用。Qt 只在 Renderer 真正应用目标后显示成功或受控提示。页面主题由可信宿主维护。

### 工作台提交与文档

WorkspaceController 在 GUI 线程维护有效 Surface、来源和递增版本。Backend 异步等待 LLM，Qt 继续非阻塞等待完整 HTTP 响应；请求身份与基准版本属于工作台控制上下文。参见[异步编排协议衔接](widget-integration-guide.md#41-异步编排的协议衔接)。编排、手动编辑、组件添加及文档客户端交付完整候选与 `Request{identity, revision}`；Controller 检查请求身份、基准版本及 GUI 线程提交资格后调用 Renderer。只有实际应用成功才更新有效 JSON、来源及版本。导出使用当前有效 JSON。默认恢复采用 profile 对应的可信预设资源。组件市场点击添加、可信预设和手动编辑都必须经该入口更新有效 JSON；AI 编排请求始终读取该 JSON 作为 `currentSurface`，前端不维护另一份布局 DSL。模型编排、确定性编译和文档请求执行期间布局操作互斥，禁用 AI 编排、市场添加、拖拽、预设、导入、导出及默认恢复；业务组件内部交互与独立 API 继续运行。成功、失败或过期后恢复操作入口。

### 文档与业务服务

- 导入（最大 64 KiB UTF-8 JSON）经 `/surface/import` 与 Qt 双重校验后提交，导出经 `/surface/export` 复核并由 QSaveFile 原子保存，恢复默认使用 [profile 对应的可信预设](../shared/layout-presets/)。
- Calculator 通过既有业务 API 写入有效计算记录，History/Stats 独立读取 SQLite 后端查询结果，组件间没有因重排产生新的网络或数据绑定合同。
- 环境监测模块运行独立模拟器，每 1–4 秒更新三点温湿度，保留每点 60 个趋势样本和最多 50 条告警。 `GET /api/monitoring/snapshot` 查询单进程递增 revision 与数据源 instanceId，`POST /api/monitoring/alarms/{id}/acknowledge` 幂等确认。Qt 域状态管理点和告警选择，Service 共享 2 秒单在途轮询，业务结果独立于布局提交。
- Provider Key 只由后端和验收进程读取，编排请求发送给可信本地服务。业务 DSL 不包含鉴权、URL/method、脚本、Action 或 QSS。

## 当前边界

当前只处理单一 `main` Surface、三个可选模块内的十类 Demo QWidget、Row/Column 与受控布局属性。任意样式、Grid/Dock/Splitter、重叠、响应式断点、动态业务逻辑等均未开放。SurfaceSpec v0.1 不提供 `width/height` 等像素尺寸字段，组件尺寸由布局权重与业务 QWidget 自身尺寸策略共同决定；组件边缘拖拽缩放需另行评估协议扩展。真实存量 QWidget 的 GUI 线程、parent/reparent、依赖 ABI、业务权限、复杂 native 控件与生产级并发仍需认证或扩展。

当前编排任务原生异步执行、会话及对话布局的持久化、会话内短期记忆属于[下一步工作清单](next-development-tasks.md)中的待实施能力。当前能力的可验证结论见[评测报告](verification-and-evaluation.md)。
