# 扩展 Change 创建与实施路线图

更新日期：2026-12-18

## 文档定位与使用方式

本文是后续 OpenSpec change 的优先级、范围边界和验证门禁的权威入口。创建新 change 前应先读取本文，再按主题查阅以下资料：

- [项目后续扩展方案](evolution-and-scaling-plan.md)：异常、并发、评测、LLM 长尾、真实组件和集中部署的详细技术方案；
- [技术架构](technical-architecture.md)：当前已实现的协议、模块职责和不变量；
- [验证与评测报告](verification-and-evaluation.md)：当前实际执行结果、问题证据和数字口径；
- [`reject-unsupported-capabilities`](../openspec/changes/archive/2026-09-18-reject-unsupported-capabilities/)：已归档的 P0 首版实现。
- [`add-llm-intent-classifier`](../openspec/changes/archive/2026-12-18-add-llm-intent-classifier/)：P0 后续收敛，任务 18/18 已完成并归档。
- [`expand-provider-intent-coverage`](../openspec/changes/archive/2026-12-21-expand-provider-intent-coverage/)：已归档的 P0 五类真实语料扩充与首轮验收 change。
- [`improve-provider-output-reliability`](../openspec/changes/improve-provider-output-reliability/)：当前 P0 后续 change，承接模型输出优化、空布局兜底与真实复验。

本文不重复上述文档中的算法细节。后续 change 只提取当前阶段必需的内容，不应把整份扩展方案一次性实施。

## 总体顺序与依赖

```text
P0 能力越界与假成功
        │
P1 统一异常合同
        │
P2 最小并发治理
        │
P3 评测闭环
        │
P4 LLM 长尾治理
        │
P5 真实组件小批认证
        │
P6 按证据扩展选择机制或集中部署能力
```

P0–P3 是近期主线。P4、P5 不得提前挤占异常、并发和评测闭环；P6 必须满足对应触发条件后才创建 change。评测不是到 P3 才开始：P0–P2 每个功能点都必须先增加最小回归，P3 再把分散证据组织成统一数据集、runner 和报告。

| 优先级 | 建议 change | 解决的主要问题 | 与前一阶段的关系 |
|---|---|---|---|
| P0 | `reject-unsupported-capabilities` / `add-llm-intent-classifier` | 关闭能力被 Provider 忽略后产生合法 DSL 和假成功 | 首版已归档，统一 LLM 调用的离线验收通过；当前真实验收见下一项 |
| P0 后续 | `expand-provider-intent-coverage` | 真实语言覆盖不足，模糊请求、未知组件、闲聊和 DSL 失败的处理不完善 | 已归档，首轮真实 Provider 与 Qt 重放通过 138/140 |
| P0 优化复验 | `improve-provider-output-reliability` | 模型格式错误、空布局备用、DeepSeek 当前模型配置 | 承接上轮 5.3，使用原冻结语料和独立新报告验证修正 |
| P1 | `standardize-composition-errors` | 错误阶段、原因、重试语义和用户动作不统一 | 复用 P0 的 `stage=intent` 先例，扩展到全链路 |
| P2.1 | `bound-compose-concurrency` | 阻塞 Provider I/O、无显式在途上限、共享请求状态 | 依赖 P1 的稳定过载和 Provider 错误合同 |
| P2.2 | `coalesce-calculation-reads` | 多个 History/Stats 实例放大相同只读轮询 | 与 P2.1 独立提交，避免混合后端编排和业务 Service 风险 |
| P3 | `build-composition-evaluation-v2` | 缺少结构化 oracle、故障矩阵、状态序列和容量报告 | 以 P0–P2 的真实合同为数据模型，不能提前假设结果 |
| P4 | `improve-llm-long-tail` | 用户等待体验、Provider 长尾及可证明安全的降级 | 由 P3 的时延和故障数据决定具体功能，不预装全部机制 |
| P5 | `certify-first-real-widgets` | 真实 QWidget 的 parent、状态、Service 和生命周期兼容性未知 | 可靠性与评测底座稳定后再接入代表组件 |
| P6.1 | `improve-component-selection` | 组件增多后出现召回、混淆或 token 问题 | 只有真实组件数据证明现有全量 Catalog 不足时创建 |
| P6.2 | `scale-centralized-deployment` | 多实例、租户、全局配额和中心数据库需求 | 只有部署方式确定且容量数据触发时创建 |

## P0：能力越界与假成功

### 当前状态

首版能力拒绝 change 已归档。后续 `add-llm-intent-classifier` 将规则和独立分类器路径收敛为一次统一 LLM 调用，18 项任务均已完成并归档，主规格已同步。详细合同见[技术架构](technical-architecture.md#capability-policy-与统一意图元数据)，实测结果见[验证与评测报告](verification-and-evaluation.md#统一调用启用门槛)。

已归档的 [`expand-provider-intent-coverage`](../openspec/changes/archive/2026-12-21-expand-provider-intent-coverage/) 完成 140 条固定真实 Prompt、五类应对策略、模糊布局可渲染 oracle、失效兜底与真实 Qt 回放，首轮真实结果 138/140。

当前 [`improve-provider-output-reliability`](../openspec/changes/improve-provider-output-reliability/) 承接原 5.3，按首轮失败证据优化 Prompt 和空业务布局备用、迁移 DeepSeek 最新推荐模型名，并复验原 140 条冻结语料。验收细则和实施任务以该 change 的规格、设计和 tasks 为准。

### MVP 范围

- 使用版本化能力策略和单次 LLM 调用，同时产生意图元数据及原 LayoutPlan；
- 在 Parser 前校验能力元数据，拒绝明确的样式、行为、代码、数据请求及协议外布局意图；
- 模型声明关闭子意图时整体拒绝，元数据无法验证时返回 `intent_uncertain`；
- 固定 `PB-048` 为 `unsupported_capability` 回归，并断言 LLM 1 次、Parser、Compiler、Renderer 零调用；
- 保持既有 `unsupported_layout`、LayoutPlan、SurfaceSpec、Catalog 和 Renderer 合同兼容；
- 增加 Qt 中文提示和错误后继续合法编排的恢复测试。

### 验证条件

- `PB-048` 不再产生 Surface 或假成功；
- 否定表达和合法组件名称碰撞不被误拒绝；
- 失败后活动 Surface、宿主主题和业务 QWidget 状态不变；
- backend 全量测试、两套 GCC/Qt frontend CTest、源码策略检查和 UI smoke 全部通过；
- 离线合法布局误拒绝、关闭能力下游调用、语义 no-op 和异常 `intent_uncertain` 满足启用阈值，真实样本另按授权及固定预算验收。

### 明确不做

独立分类器、第二次模型调用、完整统一错误合同、并发、缓存、重试、熔断及真实组件认证均留在当前 MVP 范围之外。

## P1：统一异常合同

### 建议 change

`standardize-composition-errors`

### MVP 范围

- 在兼容现有 `code/message/diagnostics` 的基础上统一 `stage`、`reason`、`retryable`、`retryAfterMs` 和 `requestId`；
- 区分请求、准入、Provider 配置、连接、读取、429、5xx、Provider 内容、LayoutPlan、Compiler、传输和 Qt 阶段；
- Provider 错误不得全部收敛为 `llm_provider_error`，确定性缺陷不得通过重试 Provider 掩盖；
- 错误响应明确说明新页面是否应用，且不返回密钥、Provider 原文、内部 URL 或敏感 Prompt；
- 使用可控 fake 覆盖最高风险异常，断言首次失败阶段和页面不变。

### 完成条件

- 每种已纳入 MVP 的异常均有稳定 HTTP 状态、code、stage、reason 和用户动作；
- Qt 只根据结构化字段决定行为，不解析 message 猜测是否重试；
- 所有失败路径保持最后有效页面，下一次合法操作可恢复；
- 不增加自动重试、缓存或熔断。

## P2：最小并发治理

### P2.1 编排并发

建议 change：`bound-compose-concurrency`

MVP 使用异步 I/O，不新增通用线程池：

- 将同步 `/compose` 和阻塞 `urlopen` 改为 FastAPI 异步路由及应用生命周期内复用的 `httpx2.AsyncClient`；
- 移除 Adapter 的共享 `last_response_content`，Prompt、响应、诊断和计时全部进入请求局部上下文；
- 初始配置以 Provider 最大在途 4、最多排队 8、排队截止 1 秒为受控起点，所有值可配置；
- 本地模式保持单 Uvicorn worker 和 SQLite，不引入 Redis、消息队列、Celery 或多进程全局锁；
- 现有验收 runner 改用请求局部返回值或专用捕获包装器，审计能力不得因移除共享状态而退化。

定向负载至少覆盖并发 1、4 和 8，以及慢 Provider、队列满、取消等待和乱序完成。完成时必须证明 Provider 在途数、连接数和排队数有界，超额请求按 P1 合同快速失败，且不同 Prompt、Surface 和 Provider 内容不串线。

### P2.2 业务只读请求合并

建议 change：`coalesce-calculation-reads`

- 在共享 `CalculationService` 中分别合并完全相同的 `FetchRecords` 和 `FetchSummary` 在途请求；
- 新订阅者复用现有结果，完成后广播给等待组件；
- 写请求保持独立，不进行合并或自动重放；
- 慢响应不得产生同资源重叠轮询，组件销毁后回调不得访问失效对象。

该 change 单独提交和验证，避免将 Qt 业务 Service 生命周期风险混入 Provider 并发改造。

## P3：评测闭环

### 建议 change

`build-composition-evaluation-v2`

### MVP 数据资产

1. 一个带封闭 Schema 和完整 oracle 的主 Prompt 语料；
2. 15–20 条 critical smoke，先覆盖七场景、样式、Action、混合意图、no-op、队列满和晚到结果；
3. 最小状态序列，覆盖成功→失败→恢复、取消/乱序和 staging 失败；
4. 首批 12–15 个最高风险确定性故障注入，后续再扩展到 35–50 个；
5. 单请求、并发 4、突发 8 和持续慢 Provider 四类负载配置。

### 数据生成方法

- 从能力策略、布局语义、current Surface 状态和异常矩阵生成可解释的组合，而不是随机堆积 Prompt；
- 使用同义改写、左右/上下反转、加入关闭能力子句、权限收缩和边界值配对等变形关系扩大覆盖；
- 属性生成必须保存 seed 和最小缩减结果；
- LLM 可以辅助提出候选措辞，但不得生成或裁定自己的 oracle；
- 现有 50 条基线逐步补充结构、增删、稳定 ID、错误阶段和页面状态断言，不要求第一天达到长期目标 `160 + 6N`。

### 核心指标

分别报告合同合法率、意图满足率、正确受控拒绝率、语义 no-op 率、首次失败阶段、状态保留率、Provider/排队/端到端时间、吞吐、最大在途、队列峰值和资源峰值。小样本报告 count、p50、p95 和 max；样本不足时不得将单个 max 包装成稳定 p99。

离线 L0–L3 全部通过后才能运行真实 Provider。真实调用的次数、费用、Provider/model 和完整/中断状态必须进入报告，失败样本和固定分母不得被隐藏。

## P4：LLM 长尾治理

### 建议 change

`improve-llm-long-tail`

### 创建前置条件

P3 已能区分 queue、connect、first byte、Provider total、本地编译和用户可见总时长，并能复现主要故障类别。

### 按证据逐项引入

1. 先增加软等待提示、主动取消和 generation 防过期提交；
2. 再评估批准模板和上下文完全一致的短 TTL 精确缓存；
3. 只有瞬态错误数据支持时增加最多一次、受总 deadline 约束的重试；
4. 只有连续 429/5xx/超时形成真实放大效应时增加短时熔断或自适应并发；
5. 后台 job、备用 Provider 和双 Provider 竞速不属于默认范围，必须分别证明长连接、恢复、费用和合规需求。

每项机制应独立完成测试和冒烟后再进入下一项，不能用降级命中率掩盖错误分类或意图不满足。

## P5：真实组件小批认证

### 建议 change

`certify-first-real-widgets`

第一批只选择少量能够覆盖不同风险的组件，例如普通表单、Model/View 列表和带 Service/异步状态的详情或监控面板。默认直接注册，只有可复现的不兼容证据才增加薄 Adapter；无法安全 reparent、构造阻塞 GUI 或权限边界不清的组件继续保留原入口。

每个组件必须通过“创建—首次显示—重排复用—失败回退—移除销毁—再次创建”生命周期套件，并声明输入、选择、滚动、草稿、timer、Service 请求数或 QObject 销毁计数等状态探针。不得为了接入首批组件扩展 SurfaceSpec、建立通用 Adapter 框架或修改全局 Renderer。

## P6：条件触发的后续扩展

### P6.1 组件选择机制

只有真实组件增加后出现以下证据之一才创建 `improve-component-selection`：

- 全量 Catalog token 明显增加 Provider 延迟或费用；
- 业务别名无法由 type/description 稳定识别；
- 近邻组件混淆使 top-k recall 或最终选择准确率低于业务门禁。

升级顺序为 Catalog 业务域和别名、本地确定性候选召回、少量批准模板，最后才评估独立分类器或 embedding。不得直接引入向量数据库或第二次 LLM 调用。

### P6.2 集中部署扩容

只有部署方式确定为多用户、多实例或跨主机服务，并且 P3 容量数据证明单实例不足时才创建 `scale-centralized-deployment`。鉴权、租户、中心数据库、全局 Provider 配额、Redis 和任务队列应按公司平台约束分别证明必要性；不能把单进程 semaphore 当成全局并发上限。

## 所有 Change 的共同门禁

### MVP 与兼容边界

- 一个 change 只解决一个主要风险；发现相邻问题时先记录证据，不顺手扩大协议或架构；
- 优先保持 LayoutPlan、SurfaceSpec、Catalog、稳定 ID、双重校验和 Renderer 原子提交不变；
- 编排改动不得改变 Calculation API、SQLite 合同或业务 QWidget 内部行为，除非 change 明确以该模块为目标；
- 现有错误码、Provider 语料和审计报告需要兼容迁移，历史结果不得被新期望静默覆盖；
- 没有可信新目标时不提交，失败不得自动恢复默认而丢弃业务状态。

### 每个功能点完成后的验证

1. 先运行新增或受影响模块的定向单元测试；
2. 运行对应 Backend API、Qt Client/Renderer 或业务 Service 的集成冒烟；
3. 运行全部 backend unit 和 integration；
4. 在受控 Ubuntu 环境运行 GCC 7.3.0 与 9.3.0 的完整 frontend CTest；
5. 运行源码策略检查；修改 UI、布局或文案时追加单窗口及 100%/125%/150% UI smoke；
6. 只有 Provider、Prompt、Catalog 或能力策略发生相关变化且离线门禁全部通过时，才运行明确计数和费用的真实 Provider 验收。

任一步失败都应先修复或回滚当前功能点，不得继续堆叠下一项功能。测试报告记录实际分子、分母和环境，不沿用历史通过数字冒充本次结果。

## 新 Change 创建时必须同步的上下文

后续 proposal、design、specs 和 tasks 至少应回答：

- 本 change 对应本文哪个优先级，依赖的前序 change 是否已经完成并归档；
- 使用了哪一条已确认问题、评测样本或容量数据作为立项证据；
- MVP 要解决的唯一主要风险及明确不做的相邻能力；
- 哪些现有 OpenSpec capability 被新增或修改，哪些协议和业务合同必须保持不变；
- 每个功能点的定向冒烟、完整回归、旧业务保护和失败回滚方式；
- 完成条件是否可由稳定 code、结构化 oracle、调用次数、状态哈希或资源上限验证；
- 若属于 P4–P6，触发条件是否已经由 P3 或真实组件认证数据满足。

缺少上述任一关键信息时，应先补充探索或测量，不直接扩大实现范围。
