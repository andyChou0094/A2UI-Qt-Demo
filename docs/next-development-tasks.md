# 下一步工作清单

更新日期：2026-12-22

## 开发定位与前置条件

项目面向通用 Qt 低代码工作台。已接入的业务组件是供用户选择和组合的独立能力，用户可从组件市场添加组件、手动编辑布局、导入预设布局，也可通过自然语言完成 AI 编排。环境监测、计算记录和本地工具是演示业务模块。

以下三项为本轮[组件模块化接入与架构改造](../openspec/changes/standardize-widget-integration/proposal.md)完成后的工作，实施时分别创建 OpenSpec change。当前执行范围见[当前开发任务清单](current-development-tasks.md)。

| 建议顺序 | 后续 Change | 目标 | 依赖 |
|---|---|---|---|
| 1 | `add-component-market` | 用户可见的组件市场、模块分组、可信布局预设及添加组件 | 模块装配、Effective Catalog、统一工作台控制器 |
| 2 | `manual-workspace-layout-editing` | 从市场拖入组件、工作台内拖动重排及其它受控手动编辑 | 组件市场、共享确定性编译及工作台控制器 |
| 3 | `async-composition-execution` | 原生异步 I/O、异步编排任务 API、资源隔离与并发评测 | 模块化架构、Catalog 快照、统一提交与布局版本；宜在手动编辑完成后开展交叉操作评测 |

2026-12-22 架构验收复核：模块装配、有效 Catalog、可信预设、确定性 Compiler、WorkspaceController 及布局版本已实现并通过离线合同。第 1 项具备技术前置条件，第 2 项仍依赖组件市场，第 3 项的模块化技术前置条件具备，异步任务基线 S0 和实际 Provider 预算待独立立项确定。详见[组件模块化验收](verification-and-evaluation.md#组件模块化离线验收2026-12-22)。

第 3 项的技术前置条件由本轮架构改造提供，必要时可在组件市场和手动编辑实现前独立推进。独立 MQ 保留在[后续扩展方向](evolution-and-scaling-plan.md#并发与一致性治理)，依赖已验收的异步实现和实测需求。

```text
组件市场 / 手动编辑 / AI 编排 / 模板及文档
                 ↓
        受控 LayoutPlan（编辑与 AI）
        或完整 SurfaceSpec（模板及导入）
                 ↓
     确定性 Compiler / Backend Validator
                 ↓
     WorkspaceController（Surface + revision）
                 ↓
            Qt Validator / Renderer
                 ↓
          已装配的独立业务 QWidget
```

## 一、用户可见的组件市场

### 业务需求

用户无需编写代码即可浏览、搜索、选择和添加已启用的业务组件，并能够了解组件用途、所属模块和实例限制。组件均为可选，任意布局可混合不同业务域或只使用其中一个组件。

### 实现方案

- 基于本轮统一的 Effective Catalog 构建只读组件库，按可信业务模块分组，使用 `type`、`displayName`、`module`、`description`、`version`、`multiple` 和布局提示；有需要时增加可信本地 `icon` 资源标识。模型及用户界面的类型授权来自同一 Catalog 快照，前端实际可创建性由 WidgetRegistry 保证。
- 在通用 HostShell 增加可折叠组件库，提供搜索、模块过滤、组件用途与可添加状态。多实例限制在实际提交时仍由确定性校验执行，已有单实例可明确提示用户定位或移除。组件市场提供点击添加入口及供后续拖拽使用的受控组件类型标识。
- 将可信模块默认布局和跨模块布局示例作为独立的 SurfaceSpec 预设资源，展示可用预设、预览或必要说明、应用操作。应用预设前检查所有组件在当前 Effective Catalog 中可用，复用文档双校验和原子提交，预设引用禁用类型时给出明确诊断。
- 在 Backend 提供供手动方式使用的确定性计划编译入口，接收当前 Surface 与用户生成的 LayoutPlan，复用现有 Compiler、Catalog、Policy 及 Validator。点击添加在当前 Surface 上生成 `new` 业务叶与确定性落点，原组件通过 `existing` 引用保持身份；该过程无模型调用。
- 组件市场中的组件由可信部署装配，用户通过组合已授权组件使用低代码平台。运行时下载第三方插件或动态执行组件包属于有实际需求后单独评估的方向。

### 验收目标

- 启用的组件均可被用户发现、搜索、选择及合规添加，禁用、未注册或超出多实例限制的类型无法进入有效布局。
- 组件与模块独立可选，计算记录、监测、本地工具可分别使用或自由混排，空工作台可以从市场开始搭建。
- 合法预设可应用，不可用预设保留当前有效页面并提示原因；添加和预设应用都进入统一工作台提交入口。

## 二、手动拖拽布局编辑

### 业务需求

用户可以将组件从市场拖到工作台，也可以移动在用组件、删除组件及调整当前支持的相对布局。手动编辑和 AI 编排共同改变同一个工作台布局，原业务状态尽可能随既有组件保持。

### 实现方案

- 在 Qt 增加工作台编辑交互，通过明确的拖拽把手或编辑态处理布局操作，兼顾 QWidget 内部点击、文本选择、滚动等业务操作。拖动中显示可用落点和插入方向预览，释放鼠标后才提交目标，取消拖拽不修改页面。
- 沿用 Row/Column、嵌套布局、顺序和权重语义，支持同容器排序、跨容器移动、在目标边缘插入或构造正交嵌套容器。在没有明确业务需求与交互验证之前，绝对坐标、自由重叠、Grid、Dock 等能力继续按现有协议约束处理。
- 基于 `layout_plan_from_surface` 的转换合同，从当前有效 SurfaceSpec 构造目标 LayoutPlan。移动组件使用 `existing` 且保留其业务 ID，从组件库插入使用 `new`，删除从目标树移除对应叶子，明确保留未被修改布局属性的语义。空工作台应具有合法空容器，可接受第一次拖入。
- 使用组件市场阶段提供的确定性编译入口，与 AI 编排共用 Compiler、业务类型和复杂度校验。拖拽数据只包含受控类型或组件身份及目标位置，后端确定性分配新 ID；手动编辑无需调用 LLM。
- 将完整候选 SurfaceSpec、来源、基准 `surfaceRevision` 交给 WorkspaceController。拖拽操作不得直接修改 Renderer 维护的活动 QWidget 树。统一控制器在通过当前版本与独立 Qt 校验后原子提交；失败保留最后有效 Surface。若 AI 正在执行，提交成功的手动编辑推进版本，异步返回的旧 AI 任务因此失去提交资格。

### 验收目标

- 从市场拖入、同级重排、跨层移动、移除及嵌套插入均可复现验证；禁止的落点、失效来源或实例超限给出提示且不破坏当前页面。
- 重排已存在业务 ID 时，QWidget 身份、草稿、选择、计时器、已有业务请求和联动关系持续正确；拖动预览不改动真实业务状态。
- 同一工作台可以连续进行手动编辑、预设导入和 AI 编排；任一目标过期或应用失败均不能覆盖最后有效页面。

## 三、异步编排任务与并发治理

### 业务需求及架构前提

Qt 网络请求原本已采用 `QNetworkAccessManager` 异步发送，Backend 的同步 `urlopen` Provider 调用仍占用 FastAPI 共享线程池。原真实评测 HTTP P95 为 8.281 秒、LLM P95 为 8.277 秒，该数据说明外部模型等待占主要时延，生产并发容量仍需测量。现有结构化异常与页面保护已经可用，异步任务需要补齐身份、版本、调度和独立审计。

在组件模块化改造完成后，以新架构和 Demo 建立同步基线 S0。任务接纳时固定本任务的 Prompt、SurfaceSpec、版本、有效 Catalog 与 Policy；模型和整个校验编译链路使用一致的可信上下文。Qt CompositionClient 负责通信与结果交付，WorkspaceController 作为唯一实际布局提交入口。业务模块的独立 API、前端 Service、监测轮询、业务状态与 Agent 调度各自管理，应用通过模块生命周期统一关闭。

### 技术选型与执行模型

| 技术 | 作用 |
|---|---|
| Python `asyncio` | 事件循环、协程、任务取消与期限 |
| `httpx2.AsyncClient`（现有依赖） | Provider 原生异步 HTTP、复用连接池 |
| `asyncio.Queue(maxsize=Q)` + `W` 个 Worker | 进程内有界准入与固定在途任务上限 |
| FastAPI lifespan | 装配及关闭共享 HTTP 客户端和 Agent 任务服务，与业务模块生命周期协调 |
| Qt `QNetworkAccessManager` | 异步任务提交、查询、取消与结果交付 |

抽取统一异步编排执行服务，复用既有单次 LLM 调用、意图门控、LayoutPlan Parser、Compiler、Validator 与受控备用逻辑。短小的确定性计算先保留在事件循环，实测阻塞时再隔离至专用线程池；业务 Repository 继续维持自己的独立访问合同。兼容 `/compose` 与新增任务 API 共用同一调度服务及容量预算，独立 MQ 继续暂缓。

### API 与任务状态合同

| API | 行为 |
|---|---|
| `POST /compose/tasks` | 接收封闭的 `prompt/currentSurface/requestId/surfaceRevision`，接纳后返回 202 与任务状态，无需等待模型完成 |
| `GET /compose/tasks/{taskId}` | 查询任务状态及终态结果，未知或过期任务返回 404 |
| `POST /compose/tasks/{taskId}/cancel` | 幂等取消，返回任务当前或既有终态 |
| `POST /compose` | 保留 `prompt/currentSurface` 请求形状及直接 `surface/notice` 或结构化错误响应；等待同一编排任务服务完成 |

```json
{
  "taskId": "<server-generated-id>",
  "requestId": "<client-generated-uuid>",
  "surfaceRevision": 12,
  "status": "queued"
}
```

`succeeded` 终态可读取既有完整 `result: {"surface": ..., "notice": ...}`，notice 仅在原合同允许时出现。`failed/cancelled/timed_out` 提供既有 `error` 的 `code/message/diagnostics` 与适用的 `stage/reason/retryable`。查询 HTTP 200 表示查询成功，业务执行结果由任务状态表达。

```text
queued → running → succeeded / failed / cancelled / timed_out
   └─────────────→ cancelled / timed_out
```

- Qt 分配唯一 `requestId` 并携带 WorkspaceController 的当前版本，服务端分配 `taskId`。任务保留期内相同身份和内容重复提交返回同一任务，冲突返回 HTTP 409 `request_conflict`，模型最多调用一次。
- 等待队列满时快速返回 HTTP 429 `composition_overloaded`，服务停止接纳返回 HTTP 503 `composition_unavailable`，未知或已清理任务返回 HTTP 404 `task_not_found`。不同终态的不可逆状态及原错误语义分别记录。
- 排队取消或超时零模型调用，执行中取消中止本地网络等待或丢弃迟到结果。仍占用的执行资源计入在途容量，真正结束收尾后才释放。终态记录有限保留，清理相应重复请求索引，活动任务不因清理误终止。服务关闭停止准入、终结任务并关闭客户端及 Worker。取消本地等待不保证远端 Provider 撤回实际推理或费用。
- 既有模型网络超时与无可靠响应延续 `intent_uncertain` 等旧错误，保护模型调用及下游门控语义；执行层排队或总期限超时使用 `timed_out` 与 `timeout`，在兼容入口映射 HTTP 504。原 `/compose` HTTP 422 业务拒绝及错误兼容。兼容等待断联时请求取消对应内部任务。
- 请求级记录输入快照、模型响应审计、实际响应模型、配置摘要、调用次数、阶段耗时、失败阶段与结果，消除 `app.state.composition_metrics` 及 Adapter `last_*` 造成的跨请求覆盖。现有测试与验收 runner 改为按请求取得审计，通过异步 fake transport 或适配器注入验证；Provider 凭据及原始审计不进入普通任务响应或未脱敏报告。

### 配置建议与期限

| 配置 | 原规划初始值 | 含义 |
|---|---:|---|
| `A2UI_COMPOSITION_MAX_IN_FLIGHT` | 4 | 实际在途执行容量 W |
| `A2UI_COMPOSITION_QUEUE_CAPACITY` | 16 | 等待容量 Q |
| `A2UI_COMPOSITION_QUEUE_TIMEOUT_SECONDS` | 15 | 排队期限 |
| `A2UI_COMPOSITION_TASK_TIMEOUT_SECONDS` | 110 | 接纳至终态总期限 |
| `A2UI_COMPOSITION_RESULT_TTL_SECONDS` | 300 | 终态保留时间 |
| `A2UI_COMPOSITION_RESULT_CAPACITY` | 128 | 终态记录上限 |
| `A2UI_LLM_TIMEOUT_SECONDS` | 90 | 既有 Provider 请求预算上限 |
| `A2UI_COMPOSITION_TIMEOUT_MS` | 120000 | 既有 Qt 整次等待预算 |

初值为单机 Demo 可测起点，未来 Change 实施时按 S0 基线确认。使用单调时钟记录总截止期限，排队和网络等待均不得延长它。Provider 调用限于其配置上限与任务剩余时间的较小值，显式控制 connect/read/write/pool 超时，连接池并发与 W 协调。Qt 总预算大于 Backend 任务总预算并预留传输、状态查询余量，启动入口校验配置关系。状态查询初始间隔建议 500ms，前一次查询完成再发下一次。

### 与统一工作台控制器的交互

Qt 提交任务后可继续使用已有组件，控制台反馈排队、执行、取消、超时与最终应用。客户端保留任务及本地请求代次，取消时立即使该代次失去提交资格，停止轮询并通知 Backend；若取消时尚未获得任务 ID，收到迟到接纳回包后补发取消。提交回包丢失可在原期限内用同一 `requestId` 确认结果，避免重复模型调用。

当用户手动编辑、应用模板、导入布局或其它操作导致当前 Surface 版本改变时，WorkspaceController 拒绝基于旧版本的任务结果。即使查询获得合法 SurfaceSpec，也只有在任务身份、有效版本与原子 Renderer 提交均成立时才反馈成功。重复成功通知至多提交一次，失效任务状态不能覆盖新任务状态。等待期间业务 Service 可独立刷新和写入，关闭窗口时清理定时器与未交付回包。

### 开发步骤与测试基线

| 阶段 | 实施及验证 |
|---|---|
| S0 | 在本轮组件架构验收完成后保存同步准确源码及工作区状态、环境与脱敏配置。实现独立本地模拟 Provider、固定请求序列、HTTP 负载 runner 和临时业务数据库；记录同步 `/compose` 与混合业务基线 |
| A1 | 异步 HTTP Adapter、请求级指标、生命周期及独立编排执行服务；兼容 `/compose` 及回归 runner，使用 S0 相同负载记录 I/O 中间对照 |
| A2 | 有界队列、固定 Worker、任务 API/状态记录、期限/取消/去重/过载/清理；Qt 任务交互接入现有 WorkspaceController，验证迟到结果与业务状态 |
| A0 | 完整门禁、故障矩阵、重复负载与报告，测量兼容入口和新的任务 API 分别表现，按测量迭代配置，通过验收后冻结正式异步基线 |

负载使用相同固定响应、延迟（例如 0.1/2/10 秒）、种子、到达计划、机器环境及配置。建议从 `1`、`W`、`2W`、`W+Q`、超出容量的突发档位开始，每组预热后至少重复三次；依据 S0 结果细化目标及合理持续运行时间。通过 `/health`、计算记录查询及写入、监测快照轮询及告警确认建立混合业务负载，使用独立测试数据及确定性 Provider/监测模拟器。若手动编辑已实现，增补在 AI 等待期间插入/移动组件、切换模板和导入的反序返回测试。

| 验证类别 | 重点 |
|---|---|
| 功能与合同 | 既有冻结 oracle、关闭能力拒绝、模型最多一次调用、稳定业务 ID、前后端校验、实际 Qt 提交、`/compose` 兼容及新任务协议 |
| 任务故障 | 连接异常、429/5xx、错误 envelope、队列满、取消、重复提交/身份冲突、排队和执行超时、过期清理、关闭、迟到或乱序结果 |
| 业务与界面 | 混合业务 API、长时间等待期间组件交互、轮询及重排、过期 Surface 拒绝、Qt 工厂或渲染失败后旧页面状态保留 |
| 性能与资源 | 接纳、完成和端到端时延 p50/p95/p99（记录样本量）、排队及 Provider 阶段耗时、吞吐、业务 API P95、CPU、RSS、线程、连接数、事件循环迟滞及资源释放 |

统一比较 S0/A1/A0 的原 `/compose` 合同；新任务 API 单独统计 202 接纳与最终结果/Qt 应用时延，避免将两者混为一项收益。分开记录接纳、成功、业务拒绝、失败、取消、超时及过载分母，未执行也应留痕。旧 S0 内部指标无法取得时标记不可用，使用统一外部健康探针补充。真实 Provider 按明确预算另行验证，保持原 140 条冻结语料、评分、模型审计历史和报告独立；无预算时标记未执行，真实网络抖动与受控模拟数据分别报告。

并发正确性的硬门禁是零跨请求串线、零过期或非法结果提交及零超限实际并发，并保持现有功能、业务状态、权限约束、Backend 单元/集成、Qt 双 GCC 与源码策略等适用测试通过。从测量发现的问题出发，每轮只调整一个因素（Worker、队列、连接池、期限或轮询间隔），保留各次运行 ID、环境、配置、负载版本及原始证据；用户据实确认改善、退化或无显著变化后决定下一次迭代。

A0 验收通过并经用户确认后，保存准确源码的本地 Git commit 与独立 tag（建议 `baseline/async-io-v1`，冲突时另建唯一版本名），同时归档脱敏配置、工具链、复现实验命令、固定测试负载、原始报告和 S0/A1 对照记录。后续实验从该标签独立开展并保留历史证据。
