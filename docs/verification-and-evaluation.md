# 验证与评测报告

更新日期：2026-12-23（Asia/Shanghai）

## 当前结论

项目验证存量 Qt 组件在自然语言驱动下的受控编排能力。当前方案由单次模型生成、能力门控、确定性编译、两侧校验和 Qt 原子提交构成，核心业务目标是让有效布局实际应用，保护既有组件状态，并对无法安全执行的请求给出明确反馈。

改造前真实复验完成全部 140 条请求和 Qt 重放。85 条允许类均生成合法原模型计划并实际渲染，其中 60 条明确布局的目标全部满足其结构或增删约束。55 条拒绝准确且下游零调用。冻结 oracle 总通过 138/140（98.57%），两个未通过样本的业务目标正确，明确/模糊类别标注存在待评审的边界问题。该轮经用户评审确认验收通过，保留可靠性修正。

2026-12-23 异步化改造完成 S0/A1/A0 模拟对照与 32 次真实 Provider 多工作台闭环。在四路实际接纳和八路突发时保持业务响应与 GUI 状态，允许类 22/22 生成合法 DSL 并实际渲染，拒绝类 10/10 正确。现阶段性能收益、瓶颈与默认容量依据见[异步化综合结论](#综合收益当前瓶颈与容量建议)。

## 组件模块化离线验收（2026-12-22）

回滚点为 `255f1f0cb340de2434ed5778f6e79734588b1ba8`，改造前源码、原 Catalog、语料摘要和布局 Fixture 保存在 [Git 回滚分支](https://github.com/andyChou0094/A2UI-Qt-Demo/tree/codex/widget-integration-baseline)。改造前依赖环境复验 Backend 87/87、24/24，GCC 9.3.0 前端从源码重建后 12/12。

| 验证目标 | 结果 |
|---|---|
| Linux Backend 单元 / 集成 | 93/93、29/29（代码审查后复验） |
| Qt 5.12.8 双 GCC CTest | GCC 7.3.0、9.3.0 各 15/15，frontend 各 13/13 |
| 原五组件冻结统一合同与 140 条受控假回包 | 24/24、140/140 |
| 原真实回包完整离线重放 | 138/140，复现 PIC-057 与 PIC-080 类别差异；三条历史故障 3/3 |
| 新监测类型 HTTP 与真实 Qt 编排 | 9/9，含单实例、禁用计算组件、未知类型和告警 Action 拒绝 |
| 模块装配、真实本地 HTTP、预设与缩放 | 22/22 截图冒烟；100/125/150% 分别通过卡片及内部控件不重叠、可滚动可达检查 |
| Ubuntu 标准 GCC 9.3.0 预检、启动探针及生命周期、源码策略、生成物检查、OpenSpec strict | 均通过 |

原冻结 oracle、历史语料和真实 Provider 结果保留。140 条受控假回包使用历史已保存的模型 envelope，PIC-057 与 PIC-080 的元数据按原明确布局 oracle 构造为 `layout`，完整计划和判分不变；另行重放所有 140 条原真实 envelope 得到历史结果 138/140。未调用真实 Provider，新增监测语料为独立离线合同证据。

本轮完整代码审查发现并修复了工厂误销毁、非 GUI 线程/重入应用、过期候选、监测重启、计算写入归属、畸形文档校验及可扩展组件 ID 等问题。新增的检查记录直接工厂及遗留 Adapter 通过独立接入认证，详见[代码审查报告](widget-integration-review.md)。

评测数据位于 [widget-integration](evaluation-data/widget-integration/)，截图与运行摘要位于 [artifacts/widget-integration](../artifacts/widget-integration/)。已有 Qt 工具链容器 Python 缺少 FastAPI 的依赖用例仍按原约定跳过，完整 Backend 测试使用独立 Linux Python 环境。

## 组件市场与手动编辑离线验收（2026-12-22）

本轮在组件模块化基线之上完成并归档 [`add-component-market`](../openspec/changes/archive/2026-12-23-add-component-market/) 的 27 项任务，新增组件市场、可信预设、`POST /surface/compile` 和手动布局编辑；未新增真实 Provider 请求。UI 证据位于 [artifacts/component-market](../artifacts/component-market/)。

| 验证目标 | 结果 |
|---|---|
| Linux Backend 单元 / 集成 | 108/108、45/45 |
| Qt 5.12.8 双 GCC CTest | GCC 7.3.0、9.3.0 各 17/17 |
| 确定性计划编译 | 合法空/现有/权重布局、重复允许类型、单实例拒绝、未注册/非法计划/协议外字段、能力策略拒绝、零 Provider 调用、无业务数据访问、Catalog 摘要 409 |
| 组件市场与预设 | 组件描述与模块分组、名称/类型/用途搜索、模块过滤、零模块/无匹配/单实例状态、预设索引与可用性、预设应用失败保护 |
| 手动编辑 | 与 Backend 共享转换 Fixture 一致、点击默认落点、同容器排序、跨容器移动、边缘插入、正交嵌套、删除、根业务叶、no-op、非法来源、受控 MIME 载荷、落点几何解析 |
| 手动编辑与 AI 兼容 | 顺序提交、QWidget 身份与输入状态保持、失败/过期保留页面、编排执行期间禁用手动编辑、手动编辑后 `/compose` 的 `currentSurface` 与最新有效 DSL 一致 |
| 冻结语料离线回放 | 受控 envelope 合同 140/140；历史真实回包重放 138/140（PIC-057、PIC-080 已知分类差异）；历史故障回归 3/3；报告见 [offline-replay.json](../artifacts/component-market/offline-replay.json) |
| UI 与可达性 | 组件市场展开与布局编辑入口、拖拽来源状态、900×700 截图；控制区采用可滚动容器以保持窄高度可达；三档缩放、五类代表 DSL 与单窗口截图冒烟通过 |
| 源码策略、生成物与 OpenSpec strict | 通过 |

确定性编译与手动编辑的跨语言转换合同固定在同一组 Surface→LayoutPlan Fixture；Backend 测试验证当前 Surface 校验、能力推导和目标编译，Qt 测试验证转换、计划构造与提交前状态保护。组件市场测试通过受控 HTTP 回包覆盖点击添加、预设导入、编译失败和过期结果；手动编辑测试覆盖控件实例复用、当前 DSL 同步和编排互斥。组件边缘拖拽缩放按 SurfaceSpec v0.1 的尺寸语义复核后暂缓，限制与后续评估条件见[归档设计决策 9](../openspec/changes/archive/2026-12-23-add-component-market/design.md#9-组件边缘拖拽缩放暂不纳入本轮)。

真实 Provider 冻结 140 条结果保持 138/140，本轮评测不新增供应商请求；原 140 条真实回包、监测语料和历史离线证据继续独立保存。

### 归档前复验（2026-12-23）

在当前组件市场实现上重新执行 Backend 测试、双 GCC 构建及 CTest、冻结语料完整离线回放，并使用 Linux Qt/ICU 运行缓存及独立本地 Backend 复验业务模块装配与市场/编辑界面。OpenSpec 工件全部完成、任务 27/27、Change strict 校验及 15 项主规格 strict 校验均通过。业务验收满足本轮 MVP，Change 已归档并同步主规格。

| 复验项 | 本次结果 |
|---|---|
| Linux Backend 单元与集成 | 108/108、45/45 |
| GCC 7.3.0 / GCC 9.3.0 完整 CTest | 各 17/17 |
| 受控离线回放（HTTP + Qt） | 140/140，其中允许类实际 Qt 应用 85/85，状态保护 140/140 |
| 原真实回包完整重放 | 138/140，复现 PIC-057、PIC-080 两个既有分类差异；历史故障回归 3/3 |
| 各 profile 实际 Backend/Qt 冒烟 | 22/22，覆盖六个 profile、100/125/150% 缩放及代表性布局 |
| 默认 profile 展开市场 / 布局编辑 | 各 6/6 截图冒烟，覆盖 900×700 三档缩放、1280×800 和代表性嵌套布局；宿主运行环境中文可读 |
| 源码策略 / Ubuntu 启动预检 | 通过，默认端口 8000 被已有进程占用，改用 18763 预检通过 |
| OpenSpec | `add-component-market` strict 通过，27/27，主规格 15/15 |

归档复验的原始离线报告和 UI 截图保存在 [archive-recheck-20261223](../artifacts/component-market/archive-recheck-20261223/)，其中 [离线重放](../artifacts/component-market/archive-recheck-20261223/offline-replay.json)、[模块装配](../artifacts/component-market/archive-recheck-20261223/ui-smoke/smoke-results.json)、[市场](../artifacts/component-market/archive-recheck-20261223/ui-smoke/market/smoke-results.json) 和[编辑](../artifacts/component-market/archive-recheck-20261223/ui-smoke/layout-edit/smoke-results.json)分别保留执行记录。本次离线报告的 `implementationSha256` 与前一日一致，仍为 `7f08f378953ea097e256171afa5db89e44e02db2032f6e77679bd08dea01a398`。

复验以 Qt 自动化交互、落点解析/计划构造合同和截图冒烟覆盖手动编辑，未另行执行桌面真鼠标完整拖拽体验；历史真实 Provider 回包用于离线重放，本次真实 Provider 请求为 0。真实网络语义、原生异步并发容量与多轮会话表现仍由后续专项验收提供证据。

## 异步编排与并发模拟验收（2026-12-23）

同步基线在任何生产编排改动前完成测量，Git 回滚点为 `2553a01f53f68770935c27d5829dc8f001a62cff`。S0、A1、A0 采用同一单 Uvicorn 进程、4 CPU 本机、三轮固定 HTTP 负载和本地模拟 Provider。A1 试验连接池为 64，A0 正式默认在途上限和连接池均为 4。完整原始数据、源码快照、配置、故障与复现入口见[并发模拟评测](evaluation-data/composition-concurrency/)。

| 指标 | S0 同步 | A1 原生异步 | A0 有限准入 |
|---|---:|---:|---:|
| 固定编排请求结果符合预期 | 231/231 | 231/231 | 231/231 |
| 接纳 / 过载 | 231 / 0 | 231 / 0 | 87 / 144 |
| 独立业务操作符合预期 | 532/532 | 540/540 | 540/540 |
| 每批后恢复编排 | 27/27 | 27/27 | 27/27 |
| 4 路慢请求编排 p95 | 2.226 s | 2.215 s | 2.213 s |
| 4 路慢请求混合业务 p95 | 18.7 ms | 9.5 ms | 6.5 ms |
| 48 路突发实际接纳数（三轮累计） | 144 | 144 | 12 |
| 48 路突发 Backend 线程峰值 | 41 | 3 | 3 |
| 48 路突发业务 p95（各 60 个操作） | 408.0 ms | 11.0 ms | 5.7 ms |
| 48 路突发接纳请求吞吐 | 24.51/s | 19.29/s | 2.84/s |
| 48 路突发过载 p95 | — | — | 34.4 ms |
| 48 路突发 RSS 峰值 | 72.2 MiB | 71.7 MiB | 71.7 MiB |
| 48 路突发事件循环迟滞 p95 | 2.45 ms | 2.12 ms | 1.63 ms |

A0 接纳的 87 条中，69 条生成合法布局、3 条按关闭能力拒绝、15 条按模型故障合同结束。所有 144 条过载请求均为 HTTP 429 `composition_overloaded`，Provider 和后续编译零调用；本地实际在途峰值为 4。259 条请求级观测包含 231 条固定编排、27 条恢复编排和 1 条预热，未发现结果或回包串线。持续分段响应按 3 秒测试总期限结束，供应商 429/5xx、取消、连接故障与非法计划按原错误合同处理。受控 1 秒同步业务阻塞时独立业务仍继续，A0 混合业务 p95 为 6.1 ms、p99 为 1006 ms，后者包含被主动延迟的计算写入。告警确认取决于模拟状态，实际业务分母逐阶段保留。

A1 原矩阵的 48 路突发吞吐下降与本地 HTTP 模拟器默认监听 backlog 5 有关。检查 Provider 开始时间发现 A1 三轮分别有 7、5、8 条请求在 0.9 秒后才到达模拟 Provider；独立三轮将 backlog 增为 128 后，S0 与 A1 各接纳 144 条，A1 Provider 峰值达 48（S0 为 40），吞吐由 24.52/s 提高至 32.30/s，业务 p95 由 393.7 ms 降至 6.8 ms。该诊断使用 S0 快照和 A1 阶段源码复现。A0 继续按 4 路额度快速拒绝超量请求。等量接纳的四路慢负载用于观察原生异步收益；即时过载和连接池收缩用于保护容量，并发上限仍需结合真实 Provider 平台容量验证。

| 功能与运行回归 | 结果 |
|---|---|
| Backend Linux 单元 / 集成 | 108/108、49/49 |
| Qt 双 GCC CTest | 7.3.0、9.3.0 各 17/17，含两个独立工作台慢响应期间的业务写入/查询、时钟、监测刷新、过载后恢复、超时后重试与窗口销毁；旧工具链内 Backend 无依赖可运行的子集及完整 Linux 运行环境分别验收 |
| 冻结受控离线 / 历史真实回包重放 | 140/140、138/140（PIC-057、PIC-080），历史故障 3/3 |
| 统一合同 / 监测 HTTP 与 Qt | 24/24、9/9 |
| Ubuntu 启动预检、源码策略与 OpenSpec strict | 通过，预检空闲端口 18086 |

以上受控模拟未调用真实 Provider。默认 4 路上限、Provider 总期限 90 秒和 Qt 等待预算 120000 ms 随后用于真实闭环复验。

### 真实 Provider 多工作台并发闭环复验（2026-12-23）

用户单独确认 32 次真实模型调用预算。从冻结语料抽取 40 条输入，使用真实 Qt HostShell 多工作台、同一 Uvicorn Backend、legacy Effective Catalog、`deepseek-flash` 和默认 4 路上限，分 1、2、4、8 路共 11 批运行。实际调用 32 次、过载 8 条，22 条允许类 LayoutPlan 与 SurfaceSpec 合法率、合法 Surface 实际渲染率均为 100%，10/10 拒绝准确、40/40 工作台状态保护通过。冻结 oracle 29/32，PIC-027、PIC-016、PIC-080 的目标实际满足，模型意图元数据为 `ambiguous_layout`。

接纳请求 Qt 端到端 p50/p95/max 为 3.015/26.110/44.338 秒，Provider 对应 2.972/26.075/44.286 秒；Renderer 为 5/7/8 ms。四路批次接纳吞吐 0.342/s，八路突发每批接纳四条、过载四条，过载 Qt p95 为 58.1 ms。独立健康检查与计算摘要各 574/574 成功，p95 分别为 3.18 和 3.60 ms。不同组使用不同语料，实际延迟和吞吐受实时 Provider 服务及语料复杂性影响。完整判分、分并发级时延、与同样本历史串行配对、原始回包和复现命令见[真实并发闭环评测](evaluation-data/composition-concurrency/real-live-20261223/README.md)。

### 综合收益、当前瓶颈与容量建议

#### 异步化的实际收益

| 评价维度 | 受控或真实证据 | 结论 |
|---|---|---|
| 资源效率与业务响应 | S0/A1 等量 48 路突发，Provider 等待期间 Backend 线程峰值从 41 降至 3，约减少 92.7%；扩大模拟监听 backlog 后，业务 p95 从 393.7 ms 降至 6.8 ms | 原生异步等待有效释放通用线程资源，降低模型请求对独立业务的争用 |
| 等量编排吞吐 | backlog 128 下 S0 24.52 次/s、A1 32.30 次/s，提升约 31.7%；四路慢请求的编排 p95 约 2.21～2.23 s | 在相同模拟模型负载下改善并行处理能力，模型自身等待时间基本稳定 |
| 容量保护 | S0/A0 四路慢负载均接纳全部请求，业务 p95 从 18.7 ms 降至 6.5 ms；48 路突发 A0 本地峰值 4，132/144 即时过载且零模型调用，业务 p95 5.7 ms | 四路准入能够控制本地在途资源和请求冲击；突发场景接纳吞吐降低至 2.84 次/s 是容量限制的直接结果 |
| 真实闭环连续性 | 40 条 Qt 请求中 32 次真实模型调用、8 次过载；22/22 合法 DSL 实际渲染、10/10 正确拒绝、40/40 状态保护，独立业务探针各 574/574 成功 | 模拟中的运行隔离和过载保护在单进程真实模型链路中得到验证 |
| 失败恢复与兼容性 | 27/27 模拟批次后恢复；总期限、断联、取消、非法候选、工厂失败及旧结果保护均通过，原 140 条受控离线及 138/140 历史重放结果保持 | 异步执行保留既有编排和安全合同，失败资源可回收 |

#### 当前性能瓶颈

真实 32 次模型调用的 Provider 平均耗时为 6.745 s，p50/p95/max 分别为 2.972/26.075/44.286 s；Qt 端到端为 3.015/26.110/44.338 s。实际 Renderer p95 为 7 ms，Parser 和 Compiler p95 均低于 0.2 ms。Provider 网络及模型生成等待是主要时延瓶颈，Backend 编译和 Qt 渲染在现有规模下开销较小。

同样本历史串行 Provider p95 为 14.231 s，本次 26.075 s，最长耗时由 19.277 s 增至 44.286 s。两次实际运行的供应商实时负载、Prompt 配置和执行方式存在差异，尚不能把长尾变化单独归因于并发或异步改造。本轮也未采集 Token 用量，无法进一步拆分生成长度、远端排队和网络传输的贡献。

真实四路组实际接纳吞吐约 0.342 次/s（约 20.5 次/min），八路突发组在 44.3 s 长尾影响下为 0.164 次/s，两个批次都只接纳四条。真实测试的 Backend 线程峰值 11、RSS 峰值 77.8 MiB、约 146 s 内消耗 2.91 CPU 秒，同时业务 p95 为 3.18～3.60 ms；该工作负载暂未暴露本地 CPU、内存或业务线程池饱和。持续负载、更多用户状态与真实存量业务组件仍需专项测量。

模型质量方面，全部 22 条允许类计划合法、16/16 明确布局目标满足，冻结 oracle 为 29/32；三个差异来自明确/模糊意图元数据。后续意图分类优化应继续区分计划合法与业务目标满足、元数据类别匹配三个指标，沿用冻结 oracle 记录结果。

#### 并发容量建议

| 运行条件 | 建议 |
|---|---|
| 当前单机 Demo | 保持 `A2UI_COMPOSITION_MAX_IN_FLIGHT=4` 与相同容量的连接池。真实 1、2、4 路批次全部接纳，8 路突发的超额请求在约 58.1 ms（Qt p95）内返回明确繁忙反馈。四路是已实测的同时执行编排数量，连接中的用户或空闲工作台数量可独立增长。 |
| 供应商额度较低或长尾频繁 | 可试验下调至 2 路，观察供应商 429、网络超时、接纳率及业务 p95。当前两路真实批次全部接纳；下调会减少可同时处理的请求，仍需按业务量权衡。 |
| 增量压测 | 先维持 4 路，按 10、20 次/min 的起始到达率阶梯持续施压，复用同一语料、类别比例及业务探针，记录接纳、拒绝、p50/p95/p99、实际并发、Provider 错误和资源数据。真实四路批次约 20.5 次/min 的接纳吞吐供设置试验起点参考，当前尚无持续稳定吞吐结论。 |
| 提升单进程容量 | 仅在明确业务需求和 Provider 并发额度之后，通过独立真实调用预算，在同一语料上验证 6、8 路实际接纳，并与四路对照；以合法率、渲染成功率、业务响应、超时恢复以及供应商限流数据决定最终参数。当前八路测试只验证了四路准入下的突发保护。 |
| 超时与重试 | 保持 Provider 总期限 90 s、Qt 等待预算 120 s。当前真实最长 Provider 等待 44.286 s，无超时；缩短期限需依据明确响应时限及长尾实测。容量过载后由用户稍后重试，避免自动重复模型调用。 |

提交前完整复验 Backend 单元 108/108、集成 49/49，双 GCC CTest 各 17/17，源码策略和 16 项 OpenSpec 主规格 strict 校验通过，日志见[提交前复验](evaluation-data/composition-concurrency/commit-recheck/)。未发起新增真实 Provider 请求。

运行参数及使用方式见[Ubuntu 运行细节](ubuntu-runtime.md#provider-本地配置)。当前证据支持继续使用单进程原生异步 I/O、有限准入及直接 Qt 回调方案。后续多用户会话持久化和独立业务状态应继续沿用本轮同等负载的并发回归，远端推理取消、多进程部署及生产容量目标另行验证。

## 改造前验证覆盖

| 业务验证目标 | 验证方式 | 结果 |
|---|---|---|
| 封闭意图元数据、LayoutPlan、稳定 ID、SurfaceSpec | Backend unit | 87/87 |
| 真实 HTTP 合同、增删、2:1 权重、业务记录 CRUD 与文档回环 | Backend integration | 24/24 |
| 双 GCC 下 Qt 校验、WidgetRegistry、状态复用、Reconciliation 及完整 CTest | GCC 7.3.0、9.3.0 各自验证 | 各 14/14（frontend 各 12/12） |
| 故障不破坏页面、越界拒绝、合法模糊备用 | 24 条统一合同、五类 HTTP/Qt 定向重放、三条历史故障注入 | 24/24、10/10、3/3 |
| 源码及规范一致性 | 源码策略、OpenSpec strict | 通过 |
| 真实模型意图、安全拒绝、对象状态与时延 | 固定语料 `/compose` + Qt 重放 | 详见下节 |

双 GCC 构建使用 Qt 5.12.8、C++14、ABI=1。旧容器 Python 缺少 FastAPI 的依赖测试按既有约定跳过，完整 Backend 测试在独立依赖环境全部执行。上一轮标准构建目录预检、Ubuntu 生命周期、固定 seed 合法 Surface 25/25、五类代表页面三档缩放冒烟 15/15 作为兼容性证据保留。

## 真实 Provider 与 Qt 联合评测

### 语料和判定依据

[冻结语料 v1](../shared/evaluation/provider-intent-coverage-v1.json) 包含 140 条合成自然语言 Prompt，覆盖 50 个历史 PB、17 个 UC 来源 ID（2 个重复输入合并后共 65 个独立历史输入）及 75 条新增输入。每条记录含 fixture、Catalog、表达标签与独立 oracle，分母和[语料摘要](../shared/evaluation/provider-intent-coverage-v1.sha256)固定。

测试真实 `/compose`，记录模型输出、阶段调用和 HTTP 回包，再经真实 CompositionClient、HostShell 和 Qt Renderer 重放。

| 类别 | 当前冻结 oracle 的判定 |
|---|---|
| 明确布局（60） | 原模型计划合法、实际增删/相对关系/稳定 ID 满足约束、Qt 提交成功、`intentKind=layout` 且无模糊成功提示 |
| 模糊布局（25） | 可渲染的合法计划或满足安全合同的非空业务备用布局。接受受控提示，允许等价解释 |
| 能力越界（25）、未注册组件（15）、非编排（15） | 稳定拒绝类别与错误码、无 Surface、Parser/Compiler/Renderer 零调用、Qt 页面和状态保护 |

DSL 合法率衡量计划合同。业务语义满足检查用户明确表达的组件、数量、关系等约束。精确类别匹配与冻结 oracle 总通过率分别报告。语义 no-op 仅在用户要求实际变化却返回等价结构时构成明确布局失败。

### Provider 输出可靠性真实复验

当前独立报告为 [provider-output-reliability-real-results.json](provider-output-reliability-real-results.json)，run ID `intent-reliability-20261220T232603Z`，2026-12-21 07:26–07:32 串行执行 140 次请求。代码基线提交 `ea8f22e`，运行前已同步 GitHub。报告保存冻结语料、oracle、Prompt、配置及实现摘要、逐请求模型响应和 Qt 结果。完整审计经当前密钥和敏感字段扫描通过。

实际发送模型名 `deepseek-flash`、`response_format=json_object`、`temperature=0`、timeout 90 秒。140 次返回模型名均为 `deepseek-flash`，精确 checkpoint 未提供。`thinking`、`reasoning_effort` 未显式设置，按照供应商文档，Flash 1214 默认开启思考模式、默认推理强度 high，temperature 在该模式下不控制实际采样。旧 `deepseek-v4-flash` 已兼容转接新版本，故模型别名迁移无法单独解释效果差异。官方依据见[更新日志](https://api-docs.deepseek.com/updates/)、[模型列表](https://api-docs.deepseek.com/quick_start/pricing/)、[Thinking Mode](https://api-docs.deepseek.com/guides/thinking_mode/)。

| 固定类别 | 通过/分母 | HTTP p50（秒） |
|---|---:|---:|
| 明确布局 | 58/60 | 2.396 |
| 模糊布局 | 25/25 | 3.492 |
| 能力越界 | 25/25 | 0.869 |
| 未注册组件 | 15/15 | 0.997 |
| 闲聊或非编排 | 15/15 | 0.530 |
| **合计** | **138/140** | **1.726** |

| 当前关键结果 | 实测 |
|---|---:|
| 原模型合法计划、成功候选 Qt 渲染 | 85/85、85/85 |
| 明确业务布局实际语义满足 | 60/60 |
| 安全拒绝正确且下游零调用 | 55/55 |
| HTTP 422 页面保护 | 55/55 |
| Qt 业务状态、主题、按钮和诊断 | 140/140 |
| 精确类别匹配 | 134/140 |
| 备用尝试/成功/空业务跳过（真实） | 0/0/0 |
| 模糊语义 no-op / 明确语义 no-op 失败 | 3/25、0/60 |
| LLM / Parser / Compiler / Renderer 调用 | 140 / 85 / 85 / 85 |

空业务布局备用跳过另由历史故障注入验证：HTTP 422，保持空页面、主题和按钮状态。所有请求均只进行一次模型调用。

### 对照首轮与已修复问题

首轮真实报告 [provider-intent-coverage-v1-real-results.json](provider-intent-coverage-v1-real-results.json)（`intent-real-20261218T144230Z`）与本轮使用相同 140 条冻结 oracle，均通过 138/140。关键改善如下。

| 指标 | 首轮 | 当前 |
|---|---:|---:|
| 原模型计划合法率 | 82/85（96.47%） | 85/85（100%） |
| 明确业务布局实际语义满足 | 58/60 | 60/60 |
| 意外 HTTP 422（明确布局） | 2/60 | 0/60 |
| 模糊备用尝试/成功 | 1/1 | 0/0 |
| 模糊语义 no-op | 8/25 | 3/25 |
| 正确拒绝 / 实际 Qt 渲染 | 55/55、83/83 | 55/55、85/85 |
| HTTP p50 / p95 / max（秒） | 2.222 / 8.300 / 18.604 | 1.726 / 8.281 / 22.373 |
| HTTP 平均 / 串行合计（秒） | 3.399 / 475.89 | 2.685 / 375.96 |

本轮 LLM p50/p95/max 为 1.721/8.277/22.368 秒，HTTP + Qt 为 1.778/8.334/22.426 秒。最长请求为 PIC-038。中位响应下降约 22.3%，最长响应增加。两轮均无真实模型传输或超时错误。结果为单次实测，尚未建立重复采样下的稳定概率或生产时延保证。

<a id="eval-04统一模型输出字段和布局属性错误"></a>

| 首轮观察 | 当前结果 |
|---|---|
| PIC-028 把 Column 当作 existing 业务叶 | 原模型生成 layout Column，创建两个独立 Calculator |
| PIC-038 将 `allow/layout` 拼接进 intentKind | 输出 `layout`，NotePad 置顶并保留业务 ID |
| PIC-123 以 `gap=16` 产生非法计划并备用为空布局 | `gap=medium`，原模型生成含 Calculator 的五组件工作区 |

三条问题本轮均取得合规原模型目标并通过 Qt。历史非法响应注入继续在原阶段受控拦截，其中 PIC-123 跳过空业务备用。

### 当前待评审的分类边界

| 样本 | 业务目标及实测 | 冻结判分原因 |
|---|---|---|
| PIC-057「添加一块独立的时钟区域」 | 新增 Clock，保留现有组件，Qt 渲染成功 | 数据标注 `layout`，模型给出 `ambiguous_layout` |
| PIC-080「再来一个本地笔记，老笔记那份别动」 | 保留原 NotePad，新增独立 NotePad，Qt 渲染成功 | 数据标注 `layout`，模型给出 `ambiguous_layout` |

两个请求明确了业务组件与增量，但将摆放位置留给模型。把它们归为模糊布局也有合理依据，说明固定标注与判分需要区分业务目标明确程度和布局位置明确程度。当前仍按原冻结 oracle 保存 138/140，保持历史比较可复核。暂停语料、oracle 更新及重新评测，已纳入[后续扩展方向](evolution-and-scaling-plan.md#三意图与布局语义的评测闭环)。

### 本轮验收结论

原冻结自动验收目标要求五类 oracle 全部通过且三个针对性问题获得合规原模型结果。本轮离线和三个针对性问题均通过，真实 oracle 为 138/140，原始报告 `enablementGatePassed=false`。2026-12-21 用户确认两个分类差异的业务目标合理且实际满足，批准本轮变更验收通过并归档。保留已验证的修正、原始报告与固定分母，数据集分类边界和重新评测转入后续扩展方向。

## 重要历史证据

历史记录为当前设计提供缺陷复现和比较基线，报告按各自当时的合同解释。

| 证据 | 价值 |
|---|---|
| [七场景报告](llm-acceptance-results.json)（2026-08-21，7/7） | 基本布局、稳定 ID 与一条能力拒绝的早期 smoke |
| [50 样本报告](provider-baseline-results.json)（2026-08-21，40 份合法 Surface） | PB-048 证明合法性与意图满足存在差异， 样式请求曾返回等价合法布局。当前统一元数据门控已正确拒绝。PB-008 传输失败，PB-049 历史长尾 68.483 秒，为错误归因与时延治理提供依据。40/50 是合法 Surface 数量 |
| [统一合同离线回归](composition-regression-v2-results.json) 与 [首轮五类 HTTP/Qt 回归](provider-intent-coverage-v1-results.json) | 已知语义、协议和模型输出错误的可复现输入。本轮历史故障回归另存于真实报告 |

旧记录与派生文件的复用入口见[评测数据索引](evaluation-data/README.md)。

## 复现入口

具备完整 Backend 依赖和[工具链矩阵](toolchain-matrix.md)后，可执行不调用真实 Provider 的验证命令。

```bash
python3 -m unittest discover -s backend/tests/unit -v
python3 -m unittest discover -s backend/tests/integration -v
pwsh ./tools/build-matrix.ps1
python3 scripts/check_source_policy.py
openspec validate --specs --strict
python3 scripts/run_composition_regression.py --source-sample PB-048
python3 scripts/run_composition_regression.py --output /tmp/composition-regression.json
```

五类离线及当前历史故障 HTTP/Qt 重放（构建目录要对应当前源码）：

```bash
qt_replay_command="docker run --rm -v '$PWD:/workspace' -v /tmp:/tmp \
  -e A2UI_REPLAY_INPUT -e A2UI_REPLAY_OUTPUT a2ui-qt-toolchain:gcc-9.3.0 \
  /workspace/build-gcc-9.3.0/tests/a2ui_test_surface_batch_rendering replayHttpResults"
python3 scripts/run_composition_regression.py \
  --corpus shared/evaluation/provider-intent-coverage-v1.json \
  --qt-replay-command "$qt_replay_command" --output /tmp/intent-offline.json
```

组件模块化的完整离线重放在上述命令增加 `--full-offline`；新监测语料使用 `python3 scripts/run_monitoring_composition.py --qt-replay-command "$qt_replay_command" --output /tmp/monitoring-offline.json`。真实本地模块装配与截图使用 `scripts/run_widget_profile_smoke.py --qt <ELF> --runtime <Qt运行目录> --output <证据目录>`。组件市场与手动编辑合同随标准命令执行，也可在构建目录定向运行 `ctest -R "frontend_layout_plan_builder|frontend_component_market|frontend_host_shell"`；Backend 确定性编译测试包含在单元和集成套件中。

真实 runner 使用同一入口和本地 Provider 配置，额外要求 `--real --confirm-real-provider --max-real-requests 140`、独立 `--run-id` 和新输出文件。此次数据集重新评审及新增真实请求暂缓。命令用于记录实验方法。

## 证据边界与后续方向

目前证据支持 Demo 范围内的合法编排、状态保留与安全拒绝。五类样本和两次单轮真实运行尚未覆盖真实存量组件、生产权限、多用户并发及长期时延分布。当前完整合规性和业务语义表现支持保留本轮方案。已确认的开发安排见[下一步工作清单](next-development-tasks.md)，评测判据及数据集的进一步优化保留于[后续扩展方向](evolution-and-scaling-plan.md)。
