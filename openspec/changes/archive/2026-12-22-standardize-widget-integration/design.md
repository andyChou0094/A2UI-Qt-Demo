## Context

动机见 [proposal.md](proposal.md#why)。现有 `a2ui_composition` 链接 `a2ui_widgets`、`a2ui_services` 并包含 `DemoWidgetRegistration`；`DemoWidgets` 汇集所有业务类，`demo_app.py` 直接管理计算数据 Repository 和 Router。Catalog 中的五类元数据与 Qt `SurfaceValidator::demoCatalog()`、两个 Schema 枚举和部分诊断形成重复定义。前端 `HostShell::applySurfaceWithSource` 与 `CompositionClient::handleFinished` 分别调用 Renderer，导致工作台提交职责不集中。

项目延续受控 Qt 5.12.8、C++14、双 GCC 工具链及回环 Backend，SurfaceSpec v0.1 与 LayoutPlan 仍保持现有 Row/Column、稳定业务 ID、完整目标双校验和原子提交语义。当前产品定位为通用 Qt 低代码工作台，业务组件及布局预设均为可选能力。

## Goals / Non-Goals

**Goals:**

- 以明确前后端模块装配、统一 Catalog、工厂及生命周期合同降低存量 QWidget 接入成本，通用编排核心可以独立于具体业务组件构建与测试。
- 迁移既有组件并提供可选择的环境监测业务模块，验证纯前端事件、可信业务 API、域内联动和定时数据同步。
- 优化组件及通用宿主视觉，建立统一布局状态、版本、提交入口及可信预设资源，为低代码手动编辑和 AI 编排提供共同基础。

**Non-Goals:**

- 用户可见组件市场、鼠标拖拽编辑和原生异步编排任务 API 由[下一步工作清单](../../../../docs/next-development-tasks.md)承接，本轮实现它们需要的共同架构合同。
- 外部 MQ、运行时第三方插件下载或热加载、自由坐标布局、动态业务 Action/数据绑定、通用事件总线及新业务状态持久化机制待明确业务需求后评估。

## Decisions

### 1. 静态业务模块与通用核心的依赖方向

选用当前受控工具链下的独立静态 CMake target 和显式装配方式。模块之间默认没有代码依赖，相同业务域的组件放在同一模块，能够共享其 Service 和域状态。当前已有 QWidget 工厂就是直接接入的基本合同，薄 Adapter 处理不可直接嵌入的遗留对象。

```text
frontend/
  app/                         通用 HostShell、应用装配、主题
  composition/                 CompositionClient、SurfaceDocumentClient、
                               WorkspaceController、Renderer、Validator
  component_registry/          WidgetRegistry、ComponentCatalog
  features/
    local_tools/                Clock、NotePad、注册入口、CMake target
    calculation/                三个计算组件、CalculationService、注册入口
    monitoring/                 五个监测组件、MonitoringService、域状态、注册入口
backend/
  agent_service/                Catalog、意图/计划/编译、文档 Router
  business/
    calculation/                独立 Router、models、repository、lifecycle
    monitoring/                 独立 Router、models、模拟器、service、lifecycle
  demo_app.py                   应用装配与整体生命周期
```

前端将 Registry 和 Catalog 从通用渲染 target 提供为小型独立接入 target（例如 `a2ui_component_registry`）。业务模块各自包含组件源文件、必要业务 Service、注册入口和 CMakeLists；业务组件仅需要 Qt 与自身业务依赖，模块注册入口使用通用 Registry。`a2ui_composition` 及通用 HostShell target 不链接任何 `a2ui_feature_*` target；最终 `a2ui_qt_demo` 应用装配层显式连接所需业务模块。旧 `DemoWidgetRegistration` 中的具体工厂迁入模块注册入口，清理反向依赖和不再使用的聚合代码。保留既有测试所需的显式注入点与可验证的调用合同。

注册入口例如 `registerCalculationWidgets(registry, owner, config, error)`，负责按 module 生命周期创建并保存其 Service，向 `WidgetRegistry` 注册可信 `QWidget *(QWidget *parent)` 工厂，捕获可信依赖并尊重 QObject 所有权。无需所有组件继承新基类。应用装配失败时明确停止初始化，避免使用部分不一致的注册表。默认静态构建可包含全部 Demo 模块，可信启用配置决定哪些模块及组件当前可创建，只有启用模块才创建业务资源。新增一个模块只需增加模块 target、注册函数、元数据及显式装配项，既有通用实现和其他模块保持独立。纯前端工具无需对应 Python 业务模块。

Backend 将已有 `mock_business_api` 的计算 Router/Repository 数据合同迁入计算业务域，保持 `/api/calculations*`、数据表及持久化路径兼容。通过 `APIRouter` 及模块提供的 lifespan（或等价 async context manager）管理资源，`demo_app.py` 使用 `AsyncExitStack` 等标准能力按可信启用配置装配和逆序清理。模块可以独立测试；`create_agent_app` 仍只运行 Agent 编排能力并使用配置指定的 Catalog，无业务 Repository 依赖。Agent 通用模块与业务模块之间的数据访问、路由、服务调用相互隔离，已有编排安全门禁保持。

### 2. 模块元数据、Effective Catalog 和可信配置

模块源元数据放在共享的 `shared/catalog/modules/` 下，按模块组织；默认设置通过显式可信 profile（建议 `shared/catalog/profiles/`）声明已启用模块及默认预设。使用一个确定性汇总/生成入口构建有效 Catalog 及两个现有 Schema 的业务枚举。模块元数据是组件定义的唯一手工来源，兼容的 `shared/catalog/component-catalog.json`、`shared/schema/layout-plan-v0.schema.json`、`shared/schema/surface-spec-v0.schema.json` 等默认生成物通过检查保持与源一致，并保留模型响应 Schema 对计划结构的引用关系。非默认 profile 的生成物写入专用运行或测试目录，避免覆盖默认资源和冻结证据；空组件集合使用禁止业务类型的合法 Schema 约束，空 Row/Column 布局仍有效。

| 可信组件字段 | 职责 |
|---|---|
| `type` | 既有或新增稳定组件类型，业务类型全局唯一，禁止占用 Row/Column |
| `version` | 组件定义版本 |
| `displayName`、`module` | 中文用户可见名称、模块归属及后续组件市场分组依据 |
| `description`、`layoutHints` | 模型语义和已支持布局提示 |
| `multiple` | 允许多实例与否 |
| `allowedDisplayFields` | 保留既有封闭展示字段约束，本轮继续为空 |

例如 `module=monitoring` 的元数据条目定义 `EnvironmentOverview` 的名称、描述及实例约束。业务 API 地址、工厂函数、C++/Python 类、信号、QSS 等由受信任代码管理。Catalog 顶级版本用于标识新增元数据结构，保持 LayoutPlan 与 SurfaceSpec 协议版本 `0.1`。

启动脚本生成或选择同一可信有效 Catalog 资产及对应 Schema，向 Qt 和 Backend 提供同一 profile/资源路径；同一实例加载一次固定快照。可通过共享规范化产物的 SHA-256 及启用模块列表进行一致性检查，Backend 的既有 `/health` 保留原字段并补充相应摘要，启动入口核对预期版本后再拉起 Qt。独立测试允许注入 Catalog 与假工厂，但正常应用初始化必须检查已装配的 Registry 类型集合与有效 Catalog 一致，重复 type、未知 module、缺工厂、重复注册或摘要不一致明确失败。纯前端离线使用及无 Provider 配置的模式保持可用；若已连接的 Backend 编排配置与前端不一致，拒绝相应编排和文档提交并提供诊断。无需运行时任意加载插件或热变更 Catalog。

将 Backend 的 `_load_catalog`、`_catalog_types` 与 Compiler 调用改为接受同一加载结果，涵盖 current Surface 校验、`layout_plan_from_surface` 备用转换、模型上下文、Compiler 和文档 API。Qt Validator 由有效元数据初始化类型及实例约束，正常运行去除 `demoCatalog()` 硬编码；测试可以注入受控 Catalog。模型的示例和错误引导检查当前有效类型并使用实际可用组件（至少按 profile 选择有效示例），不要在未启用模块时仍暗示其可选。用户名称作为元数据或受控宿主标题，具体样式、尺寸与业务行为留在可信 Qt 代码。

### 3. 组件的业务状态、生命周期与现有组件迁移

组件无需依赖其他 QWidget 的指针进行业务联动。局部输入、草稿和显示选项由实例自己持有；同一域共享选择状态以具名可信 QObject 状态对象提供，权威业务数据由对应后端及业务 Service 维护，信号槽传递类型明确的数据或状态。所有订阅与回调由 QObject 连接上下文或显式订阅生命周期保证对象销毁后失效。业务 Service 可以由模块持有并共享，实际业务写入响应关联请求 ID 和目标业务资源；读响应使用有效版本/请求序号保护，保留最后有效数据。

Renderer 现有 `id/type` 复用及暂存机制保持，业务工厂在 GUI 线程创建，不在构造、暂存或 reparent 中执行业务写入。共享 Service 的周期更新只对实际需要数据的活动消费者运行；暂存对象的读请求与订阅必须有界且可清理。对需要延迟订阅激活的组件使用可信生命周期或可见/提交状态机制；以暂存失败及重排测试证明没有重复订阅，不要求所有业务组件采用额外基类或通用事件总线。

迁移现有组件时保留原类型、业务接口、局部行为和实例约束：

| 组件 | 当前改造 |
|---|---|
| Calculator | 局部运算和原持久化合同；写入结果与 `requestId`、发起实例绑定，防止共享 signal 导致保存状态串线 |
| CalculationHistory | 原 CRUD 与定时查询；选择按记录 ID 恢复，脏备注按记录关联保留，原记录已删除时提示并避免写入其他记录 |
| CalculationStats | 原摘要查询和过期状态；较晚返回的旧查询不可覆盖更新的数据 |
| Clock、NotePad | 放入纯前端工具模块，保留定时器和草稿、独立多实例行为；Clock 继续可选，默认混合布局不必展示它 |

计算模块仍按原规格以 Backend 权威计算记录及各自查询联动，不改变其已有业务语义。对实际存在的重复查询问题，可在各自 Service 内进行等价读取控制，保持原轮询可见性，不预先设计跨域通用缓存。

### 4. 环境监测模块 Demo

选择三个模拟监测点（如 A/B/C 区），每个含稳定业务 ID、中文名称、最新温度/湿度及观测时间。Backend 模拟器由监测模块生命周期管理，根据独立的时间推进规则（例如 1–4 秒不规则间隔）及可注入随机种子更新读数，测试使用可控时间和 seed。对温度阈值越界等明确条件创建告警事件，持续越界不重复创建同一次告警。保留有界趋势（初始每点 60 个样本）与有界告警记录（初始 50 条，优先清理历史已确认记录；容量达上限时按可解释的模拟告警生成规则控制新事件）。数据在模块进程内模拟，重启重新初始化，计算模块仍提供既有 SQLite 持久化示例。

建议预定义接口 `GET /api/monitoring/snapshot` 获取含 `revision`、`observedAt`、监测点最新值、有限趋势及告警记录的快照。`POST /api/monitoring/alarms/{id}/acknowledge` 幂等确认存在的告警并返回新状态或更新快照，未知 ID 返回明确错误。数据版本在新的观测与有效业务状态变更时单调递增，告警确认状态与实际阈值观测独立表达，不将确认解释为环境异常已消失。

```mermaid
flowchart LR
    P[MonitoringPointList] --> C[MonitoringContext<br/>当前监测点与选中告警]
    L[AlarmList] --> C
    C --> O[EnvironmentOverview]
    C --> T[EnvironmentTrend]
    C --> L
    C --> D[AlarmDetail]
    D -->|确认告警| S[MonitoringService]
    S -->|查询快照 / 确认| R[Monitoring Backend]
    S --> O
    S --> T
    S --> L
    S --> D
```

`MonitoringService` 由模块装配层创建，使用 `QNetworkAccessManager` 异步访问可信接口，初始每 2 秒请求共享快照，至多一个周期查询在途，确认成功后及时通过新版本结果或重新查询同步。以快照 `revision` 丢弃旧回包，业务失败保留最后有效数据，确认进度与响应关联具体告警 ID。没有活动消费者时停止轮询；Backend 模拟器独立推进。当共享选择状态出现无效点/告警 ID 时，选择合法首个监测点和最近待确认（否则最近）告警或显示空状态。选择器和告警列表均可缺席，展示组件以当前有效或默认选择独立运行。趋势视图使用 Qt 原生 `QPainter` 绘图并保持各实例的指标选择独立。

| 监测组件 | `multiple` | 演示能力 |
|---|---|---|
| MonitoringPointList | false | 本地切换关注点，立即联动多个展示组件 |
| EnvironmentOverview | true | 最新读数、更新时间、告警未确认数和新鲜度 |
| EnvironmentTrend | true | 近期趋势、指标选择与持续刷新 |
| AlarmList | true | 告警列表与本地告警选择，展示确认状态 |
| AlarmDetail | false | 当前告警详情与可信后端确认操作 |

可信本地示例分别展示纯前端操作（笔记、计算、选择点）、前端和后端异步操作、Backend 状态影响多个组件、无用户交互的数据变化、显示实例增删和保留。与其他模块混排时无需新增跨域业务连接。即使 Agent 请求某类业务操作，仍由原 Capability Policy 拒绝。

### 5. 通用宿主及 Demo 视觉规范

宿主标题保持通用 A2UI 动态工作台，控制区、舞台、诊断及固定操作区域清晰区分，演示业务仅出现在组件内容及可信预设名称中。采用受控 Qt/QSS 的办公及业务控制台视觉系统：画布 `#EDF2F5`、卡片 `#FFFFFF`、正文 `#192E3B`、主操作 `#276C8A`、中性边界 `#C2CFD7`，状态以语义颜色（正常 `#16765B`、警告 `#A96520`、失败 `#B44048`）配合可读文字表达。保留 Noto Sans CJK SC 及系统字体回退，数值可以使用可用等宽字体。统一组件标题、适度留白（常用 8/12/16 逻辑像素）、边框、列表高亮和按钮主次；图表轴、单位、更新时间、空数据、待处理、过期与失败信息服务于实际操作，避免全局 QSS 覆盖组件内部关键样式。

现有 `initializeCard` 可迁移为 Demo 组件共用的薄视觉辅助，避免复制样式代码；存量 QWidget 自行维护其原有风格或由可信薄 Adapter 提供外边界，不强制覆盖 `QSizePolicy` 或读取内部控件树。保留现有外层滚动、Row/Column 几何语义、主题可信边界及支持的 Qt 模块。验证 900×700、宽屏及 100/125/150% 缩放，确保可辨识组件边界、焦点、关键标签与操作可达，动态状态变化不引发大幅布局跳动。

### 6. 统一 WorkspaceController 与可信预设

将当前 Surface JSON、布局来源、单调递增 `surfaceRevision` 与应用结果集中到 GUI 线程中的 `WorkspaceController`。Controller 为唯一正常业务入口调用 `SurfaceRenderer::apply`，复用现有独立 Qt 校验、暂存及原子提交逻辑。`CompositionClient` 解析兼容 HTTP 响应后交付候选 Surface、请求身份、基准版本和 notice，`SurfaceDocumentClient` 交付经服务端验证的文档；HostShell 的布局导入、导出、恢复和公开应用方法通过 Controller。宿主只负责状态及诊断展现，Adapter 或业务模块不持有 Controller 用于直接修改布局。保留既有测试/runner 的应用耗时测量和 Renderer 直接合同测试。

```text
LLM 编排回包 ───────┐
经验证的导入 ───────┼──→ WorkspaceController ──→ Renderer
可信默认/预设 ──────┘     当前 Surface + revision     │
                         ↑                         └─ 结果
                         └─ 成功才更新布局、来源及版本
```

基于当前布局执行的异步请求在发起时捕获版本和请求身份，旧请求回包无法越过统一提交前检查。任何成功完整 Surface 应用递增版本，失败保持版本值及有效 JSON。导出采用 Controller 当前有效文档，而非视图反推。版本/来源仅为应用状态，不进入 DSL；业务状态由独立对象持有。现有布局协议可通过 `layout_plan_from_surface` 与 Compiler 生成确定性目标，为后续手动编辑复用；本轮保留该确定性能力，暂不创建新的手动编译 HTTP 端点或拖拽 UI。

在 `shared/layout-presets/` 提供可信完整 SurfaceSpec：原计算工具组合（保留原五类、ID 和布局作为兼容预设及测试 Fixture）、监测组合、跨域混合组合、合法空 Column。项目默认的通用演示 profile 可使用混合预设，不将监测作为必选；本地工具、计算、监测单模块或空模块 profile 明确选取兼容预设或合法空布局。启动、默认恢复及文档导入使用同一有效 Catalog 校验；显式配置不可用模板报错，禁用模块活动布局不可自动伪装成功。已有 `/surface/default` 与 Qt 本地可信默认资源使用同一 profile 选择，保留原恢复默认接口与测试；预设可以通过现有导入操作体验，未来市场提供可视选择、拖入及直接应用交互。

### 7. 回归、接入成本和下一轮基线

- 对模块装配、构建依赖、有效 Catalog 生成/摘要与运行一致性增加确定性验证。覆盖本地工具、计算、监测单模块、混合模块、零模块以及注册/配置冲突。通过独立 core 测试、DAG 检查及实际增加监测模块证明通用 target 无具体业务依赖。
- 保持原五类组件、现有 API、合法历史文档、原始测试数据与历史报告。旧 140 条冻结 oracle 及旧 Catalog/默认初始 Fixture 用明确的兼容测试 profile 重放，保留原版本、摘要、分母与证据。对新增完整 Catalog 加独立语料及 fake Provider 合同验证，覆盖新的组件选择、单实例约束、混排、关闭 Action 拒绝和禁用模块；不同 Catalog 与语料版本分开报告。额外真实 Provider 请求与预算另行确认。
- 验证直接工厂和可信薄 Adapter接入、相同业务 ID 重排对象复用、独立业务组件、多实例响应归因、草稿、定时器、订阅、模拟监测、确认告警、旧快照丢弃、暂存失败与销毁、空模板、导入、默认恢复和过期布局。验证所有示例的视觉边界与可达性。
- 沉淀开发者接入文档，记录新增模块实际涉及的元数据、工厂、业务文件与装配项，验证没有修改通用编排算法。后续可见组件市场直接消费有效 Catalog 与预设，手动编辑复用确定性编译和工作台控制器。
- 本轮验收后才建立新的 S0 同步性能基线；后续异步化使用新版混合 Demo 的监测轮询、确认告警、计算业务和 Qt 交互，依照[下一步工作清单](../../../../docs/next-development-tasks.md)另立 Change 实施并冻结 A0。

## Risks / Trade-offs

- [模块分层变为新的耦合] → 明确 target 单向依赖、显式装配和同域 Service，测试通用核心无具体业务类型依赖；避免通用模块插件框架和跨域事件总线。
- [前后端 Catalog 或生成物不一致] → 共享有效产物、启动摘要与 Registry 校验、生成一致性测试、只加载可信已启用模块。
- [迁移影响历史测试与 ABI] → 保留已有业务类型和接口、兼容 profile/布局 Fixture，适配现有测试入口，运行完整双 GCC/Qt 受控门禁。
- [组件暂存或重排引发业务副作用] → 禁止构造时写业务数据，订阅生命周期明确，测试暂存失败、重排、销毁及晚到结果。
- [模拟监测告警与真实告警语义混淆] → 标明模拟数据来源，固定可复现条件、使用有限历史及幂等确认，确认状态与实际数值变化分开表达。
- [统一控制器引入旧回包状态竞争] → 所有候选经当前版本与身份检查，只有原子提交成功才更新工作台，其他业务状态独立管理。

## Migration Plan

1. 保留现有测试、冻结 Catalog/语料/历史布局与兼容快照，建立原组件回归基线。
2. 抽取通用注册及 Catalog target，迁移模块代码、显式启用配置及 Backend 生命周期，完成单模块、混合及空模块装配验证。
3. 迁移 WorkspaceController 和可信预设提交契约，修复现有组件多实例、轮询及草稿状态问题。
4. 按同一接入标准添加监测业务模块及组件，适配原组件视觉，验收独立与混合场景。
5. 完成离线合同、故障、工具链、视觉及接入成本验收，更新架构和接入文档。回退使用改造前对应源码与构建、旧 Catalog 和原业务数据库合同。后续工作由[下一步工作清单](../../../../docs/next-development-tasks.md)独立立项。
