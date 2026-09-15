# 项目后续扩展方案

更新日期：2026-09-10
适用范围：从当前五类 Demo QWidget 过渡到本单位真实组件，并在不放宽受控编排边界的前提下改善响应时间、并发能力和组件选择正确性。

本文负责各扩展主题的详细技术设计。后续 OpenSpec change 的实际创建顺序、MVP 边界、前置条件和统一验证门禁，以[扩展 Change 创建与实施路线图](change-implementation-roadmap.md)为准；本文末尾原有阶段分组作为技术内容索引，不再作为单个 change 的实施范围。

## 目标、原则与当前依据

项目下一阶段不是把受控编排扩展成任意 UI 生成器，而是让真实业务人员能够更快、更稳定地组合已经批准的 QWidget。所有改动继续遵守以下顺序：先证明业务问题存在，再选择最小技术手段，最后以可测指标决定是否升级。

当前方案已经证明 Catalog 白名单、LayoutPlan、稳定 ID、双重校验和事务式 Renderer 在五类玩具组件上可行；这些机制应继续保留。现阶段的主要证据与风险如下：

| 业务问题 | 当前证据 | 当前设计判断 |
|---|---|---|
| LLM 等待过长 | 50 样本 Provider 中位数 5.342 秒，最慢 68.481 秒；本地编译和校验耗时相对可以忽略 | 优化重点应放在 Provider 调用前后的短路、上下文缩减、连接复用、并发控制和等待体验，不应先重写 Compiler 或 Renderer |
| 公司使用需要并发 | `/compose` 是同步 FastAPI 路由，阻塞式 `urlopen` 由框架线程池承载；没有显式在途上限和排队策略 | 当前能承载少量并发，但无法证明在 Provider 慢请求积压时仍稳定，需要有界并发和背压 |
| 真实组件迁移成本未知 | 当前 Registry 已支持直接工厂和 `ProjectMaintainedAdapter` 两种注册类型，但只验证项目内 Demo QWidget | 保留 Registry 作为唯一接入点，默认直接注册，只有真实不兼容证据出现时才写薄 Adapter |
| 组件增多后容易选错 | 当前只有五类组件，整个 Catalog 都进入 Prompt，描述和 `layoutHints` 足以区分 | 先完善业务语义和确定性候选过滤；组件规模或混淆率达到阈值后再引入检索，不先上向量数据库或第二个 LLM |

不变的安全边界包括：LLM 不生成 C++、QML、QSS、脚本、signal/slot 或业务请求；Provider 结果不直接创建 QWidget；任何失败不提交；未经认证的真实组件仍走原静态页面或独立入口。

## 缩短 LLM 等待并改善长尾体验

### 业务需求

用户应在发起编排后立即看到请求已被接受，等待期间能够继续查看和使用最后有效页面，并能主动取消等待。常用、可确定的编排不应每次都请求 LLM；真正需要模型理解的长尾请求即使超过软等待阈值，也不应被简单视为失败。

需要区分三个时间概念：

- **反馈时间**：点击后本地立即进入“正在生成”状态，并显示已等待时长；它不依赖 Provider 返回。
- **软等待阈值**：例如 8 秒后提示“仍在生成，可取消等待”，只改变交互提示，不终止请求。具体值应由用户测试调整。
- **硬截止时间**：保护线程、连接、费用和 Provider 配额。当前 Provider 预算是 90 秒，Qt 是 120 秒；后续仍应满足 `Qt > Backend > Provider`，并给解析、校验和网络留出余量。

### 技术栈与中间件选择

第一阶段使用现有 FastAPI，并将 `urllib.request.urlopen` 替换为应用生命周期内复用的 `httpx.AsyncClient`。HTTPX 的异步客户端支持任务间共享、连接池、细分超时和连接数限制，适合当前主要由外部 HTTP I/O 构成的链路；FastAPI 的普通 `def` 路由当前会进入外部线程池，因此改为真正的异步 Provider 调用才能避免慢请求长期占用工作线程。参考 [FastAPI 并发说明](https://fastapi.tiangolo.com/async/) 和 [HTTPX AsyncClient API](https://www.python-httpx.org/api/)。

第一阶段不引入 Celery、RabbitMQ、Kafka 或 Redis。当前 Qt 与本地回环服务之间可以维持一次长 HTTP 请求，任务队列会新增任务状态、持久化、清理和一致性问题，却不会缩短 Provider 本身的生成时间。只有出现以下任一事实时才升级成 `POST /compose -> 202 + jobId` 的异步任务协议：

- 服务迁移到跨机器部署，代理或网关无法可靠维持当前硬截止时间内的长连接；
- 编排需要跨进程恢复，服务重启后仍必须继续或查询结果；
- 请求包含多个必须串并行协调的外部步骤，而不再是一次 Provider 调用加本地确定性编译。

缓存先使用进程内有界 LRU+TTL。只有多实例部署后缓存命中率因实例分散明显下降，或者必须跨实例合并相同请求，才考虑 Redis。

### 算法与编码设计

请求按成本从低到高经过以下路径：

```text
Prompt + 当前 Surface + Effective Catalog
                 │
                 ├─ 明确越界意图 ───────────────> 立即受控拒绝
                 ├─ 已批准的高频模板/精确规则 ─> 确定性生成 LayoutPlan
                 ├─ 短时结果缓存命中 ──────────> 复核后返回
                 └─ 候选 Catalog 缩减
                            │
                      有界等待/并发闸门
                            │
                    Provider -> Parser -> Compiler -> Validator
```

具体设计如下：

1. **高频意图短路**：把经过业务确认且表达稳定的布局做成版本化 LayoutPlan 或 Surface 模板，例如“订单列表左、详情右”“恢复默认工作台”。命中模板时跳过 LLM，但仍经过 Compiler 和 Validator。模板只覆盖高频、低歧义需求，不发展成通用规则引擎。
2. **明确越界前置识别**：对 Grid、Dock、脚本、任意样式等已有封闭边界做轻量确定性识别，命中后立即返回现有错误码。识别不确定时仍进入模型和确定性 Validator，避免关键词误杀。
3. **缓存键保持业务隔离**：缓存键至少包含规范化 Prompt、当前 Surface 的规范化哈希、`catalogVersion`、Effective Catalog 哈希以及权限/租户范围。命中结果仍执行当前版本 Validator；不缓存 Provider 传输失败和内部错误。
4. **缩短模型上下文**：只传当前业务叶摘要、布局树摘要和候选 Catalog，不重复传模型无需理解的完整 Schema 说明。仍保留封闭输出约束和不支持能力说明。先记录输入 token 与正确率，证明无回归后再删除提示内容。
5. **共享异步客户端**：在 FastAPI lifespan 中创建一个 `AsyncClient`，配置连接池上限、连接/读取/写入/总超时；应用关闭时统一关闭。不要每个请求新建客户端。
6. **有界并发和排队**：Provider 调用前使用进程内 `Semaphore`。等待闸门也设置短而明确的队列截止时间；拿不到名额时返回 `provider_busy` 和可重试提示，不能让请求在内存中无限积压。并发上限根据 Provider 账户配额和压测结果配置，不写死在代码中。
7. **有限重试**：编排在服务端没有业务写副作用，但重复 Provider 调用会增加费用和配额占用。只对“尚未收到响应字节”的连接建立失败、限流建议且剩余 deadline 足够等明确瞬态错误重试一次，并使用指数退避和 jitter；解析错误、语义拒绝和硬超时不自动重试。
8. **请求级状态**：为日志和响应 header 生成 `requestId`，原始响应内容作为局部变量随请求返回或记录。移除生产路径上共享 Adapter 的 `last_response_content`，避免并发请求互相覆盖；评测 runner 若需要原始内容，使用独立返回值或专用捕获包装器。
9. **客户端防过期提交**：`CompositionClient` 为每次请求维护递增 generation。取消或发起新请求后，只允许当前 generation 的 reply 进入 Renderer；旧 reply 即使稍后返回也只记录诊断，不覆盖新 Surface。取消 `QNetworkReply` 只代表客户端停止等待，不能假设 Provider 已停止计费或执行。
10. **保持完整 Surface 原子提交**：可以流式记录首 token 时间或更新“仍在生成”的状态，但在完整 LayoutPlan 解析和双重校验前不增量渲染 QWidget，避免用视觉速度换取不一致状态。

模型选型按固定评测集比较“意图满足率、受控拒绝率、p50/p95/p99、费用”，而不是只看单次速度。可以为高频简单意图选择更快模型，为复杂长尾保留能力更强的模型；双 Provider 竞速会同时消耗两份配额，除非业务 SLA 和成本共同要求，否则不采用。

## 异常兜底与处理

### 目标与统一原则

异常处理覆盖从用户输入到 QWidget 提交的完整链路，不能只围绕 Provider 超时和 429 建补丁。目标是在任何阶段都能回答五个问题：异常在哪里被检测、能否安全重试、是否存在等价降级、当前页面和业务状态如何处理、下一步由用户还是系统采取。

所有异常遵守以下原则：

1. **没有可信新目标就不提交**：只有完整通过能力、意图、LayoutPlan、SurfaceSpec 和 Qt 校验的新 Surface 才能进入 Renderer。保留最后有效页面是最终安全底线，不是唯一的用户体验措施。
2. **按失败阶段归责**：Prompt、准入、Provider、解析、编译、意图、传输、Qt 和业务组件异常分别记录，不能全部收敛成含义模糊的 `composition_failed`。
3. **只对可恢复故障重试**：网络瞬断、符合条件的 429/5xx 可以有限重试；能力越界、非法 DSL、确定性编译缺陷和组件工厂不兼容不能靠重试掩盖。
4. **降级不降低正确性标准**：缓存、模板、备用模型和后台结果必须经过与主路径相同的校验。不存在可证明等价结果时明确拒绝，不能生成“看起来接近”的页面。
5. **混合意图原子处理**：一次请求只要包含无法满足的关键子要求，默认整体不应用；不静默执行可支持部分。
6. **晚到结果不覆盖新状态**：取消、重试、Surface 更新或 Catalog 更新后，旧响应必须经过 request generation、base Surface 和策略版本检查。
7. **错误必须可行动**：面向用户说明页面是否变化、能否重试、何时重试和可用替代操作；内部诊断保留阶段、原因和 requestId，但不泄露密钥、Provider 原文或敏感 Prompt。

### 异常分类与处置矩阵

| 阶段 | 代表异常 | 默认处理 | 自动重试 | 可选兜底 | 页面/状态 |
|---|---|---|---|---|---|
| 请求输入 | 空 Prompt、超长请求、非法编码、缺字段、current Surface 非法 | `invalid_request` 或 `invalid_current_surface` | 否 | 提示修正；可显式恢复默认或从 Renderer 重新同步 | 不提交，不自动恢复默认，避免丢状态 |
| 能力与意图 | 样式、代码、Action、数据请求、Grid/Dock；互相冲突或含糊 | `unsupported_capability` 或 `ambiguous_intent` | 否 | 给出能力边界和可接受改写示例 | 整次请求不提交 |
| 准入与排队 | 本服务并发满、队列 deadline 到期、单用户配额耗尽 | `provider_busy` / HTTP 429 或 503 | 客户端按 `Retry-After` 主动重试 | 模板、精确缓存 | 页面不变，其他本地功能可用 |
| Provider 配置 | Key 缺失/失效、模型不存在、参数不支持、TLS/代理配置错误 | `provider_unavailable` | 否 | 已认证备用 Provider；通知运维 | 页面不变，不反复消耗配额 |
| Provider 运行 | 连接/读取超时、上游 429、5xx、连接拒绝、内容策略拒绝 | 按 reason 细分 Provider 错误 | 仅明确瞬态错误且有预算时一次 | 缓存、模板、熔断、备用路径、后台完成 | 无可信结果则不提交 |
| Provider 输出 | 空响应、截断 JSON、非 UTF-8、字段越界、PlanningOutcome 非法 | `invalid_planning_outcome` | 默认否 | 保存脱敏样本进入回归；必要时用户重试 | 不进入 Compiler |
| LayoutPlan | 未知 type、伪造 existing ID、重复引用、节点/深度超限、非法 weight | `invalid_layout_plan` / `unsupported_layout` | 否 | 明确边界；不做自动“修复” | 不产生 SurfaceSpec |
| Compiler/服务端 Validator | 编译后 ID 冲突、不可达节点、内部合同不一致 | `composition_internal_error` | 否 | 告警并隔离发布；使用已批准模板需重新校验 | 视为代码缺陷，不归责用户 |
| 意图一致性 | 合法 DSL 但遗漏要求、语义 no-op、选择错组件、混合意图只完成一部分 | `intent_not_satisfied` | 否 | 澄清或使用确定性模板 | 不提交，防止假成功 |
| Backend 到 Qt | HTTP 断开、客户端超时、非法响应、响应过大、晚到/乱序 | `transport_error`、`invalid_response` 或 `stale_result` | 由 requestId 去重后决定 | 查询 in-flight/短期结果，或用户主动重试 | 旧/晚到响应不能覆盖页面 |
| Qt 校验与 Renderer | 未知 Registry type、工厂返回 null/顶层窗口、parent 错误、staging 构建失败 | `invalid_surface` / `component_unavailable` | 否 | 暂时隔离故障组件，回退静态入口 | 原子提交保证活动树不变 |
| 业务组件运行 | 组件内部 API 超时、数据解析失败、轮询失败、局部保存失败 | 组件自己的业务错误 | 按业务幂等规则 | 保留组件最后有效数据、手动刷新 | 通常不回滚整个 Surface |
| 取消与关闭 | 用户取消、窗口销毁、服务关闭、下游仍在计算 | `cancelled` | 否 | 完成结果仅进入短期缓存或后台审阅 | QObject/QNetworkReply 安全清理，不自动应用 |
| 缓存/模板/策略 | 缓存损坏、版本不匹配、模板校验失败、Catalog 热更新竞态 | 丢弃该候选并记录具体错误 | 可继续主路径 | 使用同请求快照；故障模板下线 | 不把旧权限或旧协议结果提交 |

业务组件内部的数据请求失败与编排失败必须分开。例如一个已成功渲染的订单列表刷新超时，组件可以显示“数据已过期”并保留最后有效记录，不应因此拆掉整个 Surface；只有组件在 staging 阶段无法满足最基本创建合同，才阻止本次 Surface 提交。

### 统一决策流程

```text
请求校验与大小限制
        │
        ▼
能力/意图门禁 ── 越界或歧义 ─────────────> 拒绝/澄清
        │
        ▼
精确缓存/批准模板 ── 命中且复核通过 ─────> Compiler/Validator
        │ 未命中或候选损坏
        ▼
准入控制 -> Provider -> PlanningOutcome 校验
        │                 │
        │                 └─ 非法/拒绝/无结果 -> 分类降级
        ▼
LayoutPlan -> Compiler -> 服务端 Surface Validator
        │
        ▼
意图一致性检查 ── no-op/遗漏/偷换 ───────> 不提交
        │
        ▼
Qt Validator -> staging Renderer -> generation/base revision 复核
        │
        ├─ 任一失败 ─────────────────────> 保留活动树
        └─ 全部通过 ─────────────────────> 原子提交
```

每一阶段只处理自己能够证明的事实。Provider 失败不触发 Compiler；Compiler 缺陷不通过再次询问 LLM 修复；Qt 工厂失败不通过改写 Prompt 绕过；业务组件刷新失败也不伪装成布局异常。

### Provider 无结果时的分级降级

保留当前页面是最终安全底线，但不应是系统对所有无结果故障的唯一动作。应先区分失败原因，再按“无需 LLM 的确定性结果优先、有限重试其次、经认证的替代路径再次、最后明确失败”的顺序降级。

#### 失败分型

当前 Adapter 把 Provider 异常统一收敛成 `llm_provider_error`，生产阶段应在不暴露密钥和内部地址的前提下细分：

| 失败 | 含义 | 是否适合自动重试 |
|---|---|---|
| `provider_connect_timeout` | 尚未建立连接或尚未发送完整请求 | 剩余 deadline 足够时可重试一次 |
| `provider_read_timeout` | 请求已被 Provider 接收，但规定时间内没有完整结果 | 不立即重试，避免原请求仍在计算时重复计费 |
| `provider_rate_limited` | Provider 返回 429 | 仅遵守合法 `Retry-After` 且仍在 deadline 内时重试；否则告诉客户端何时可再试 |
| `provider_unavailable` | 明确的 5xx、连接拒绝或熔断开启 | 可按策略切换已认证备用路径，否则快速失败 |
| `provider_invalid_response` | 有响应但 JSON/合同不合法 | 不重试同一模型；保存脱敏诊断并进入回归 |
| `composition_deadline_exceeded` | 整个请求预算已耗尽 | 不再启动任何新外部调用 |

Qt 可以继续显示统一的用户友好摘要，但诊断、指标和重试策略必须使用真实分型。这样 429 不会被误当成普通超时，解析缺陷也不会被网络重试掩盖。

#### 降级优先级

```text
Provider 无结果
    │
    ├─ 精确缓存存在且上下文完全一致 ─> 重新校验后返回
    ├─ 命中批准模板/确定性命令 ─────> 本地生成并校验
    ├─ 可安全重试且 deadline 足够 ──> 按 Retry-After/退避重试一次
    ├─ 有已认证备用模型或 Provider ─> 受配额、隐私和熔断策略控制地切换
    ├─ 允许后台完成 ────────────────> 保存 pending 请求，稍后提示用户审阅
    └─ 无可信结果 ──────────────────> 明确失败并保留当前页面
```

1. **精确缓存回退**：只有规范化 Prompt、current Surface 哈希、Catalog/能力策略版本、权限和租户全部一致时，才可返回历史成功结果。缓存结果必须重新经过当前 Validator。不能拿“相似 Prompt”或旧 Surface 的结果冒充本次答案。
2. **确定性能力回退**：高频模板和少量严格命令可以绕过 LLM，例如恢复默认、交换两个明确点名的现有组件、应用已批准工作台模板。命令解析只接受无歧义语法并继续经过 Compiler/Validator；无法完整理解时停止，不能模糊匹配后猜测。
3. **429 主动治理**：在请求发往 Provider 前按账户配额使用并发闸门和 token bucket，尽量不触发上游 429。收到 429 后解析有上限的 `Retry-After`，加入 jitter，并在总 deadline 内最多重试一次；没有合法等待时间或等待会越过 deadline 时，返回 `provider_rate_limited` 和建议重试时间。
4. **自适应并发与熔断**：连续 429 时逐步降低 Provider 在途上限，连续成功后缓慢恢复；连续超时/5xx 达到阈值时短期开启 circuit breaker，使新请求先走模板/缓存，其他请求快速得到可解释结果，避免每个用户都等待到硬超时。熔断只影响 Provider 路径，不影响现有页面和本地业务组件。
5. **备用模型/Provider**：只有备用路径通过同一固定语料、PlanningOutcome、意图门禁、隐私审查和数据驻留要求后才能启用。若 429 来自共享账户总配额，同 Provider 换模型未必有效；跨 Provider 切换还必须满足公司采购与数据合规。默认不做双请求竞速。
6. **后台完成**：当业务接受“稍后查看结果”且长连接确实不可靠时，才启用异步 job 协议。客户端可选择“后台继续”，服务保存 `requestId`、base Surface 哈希、Catalog/策略版本和截止时间。结果到达后只通知用户审阅；仅当当前 Surface 仍等于 base Surface 时才允许应用，否则标记 `stale_result`，要求重新生成或由用户确认，绝不静默覆盖。
7. **人工可恢复操作**：失败提示同时提供“按建议时间重试”“使用已批准模板”“继续使用当前页面”三类可执行选项。导入合法 Surface 和恢复默认仍保留，但不能把恢复默认自动当成 compose 失败的替代结果。

如果 LLM 已达到硬超时且没有精确缓存、确定性模板或已认证备用结果，那么“不产生新 Surface”仍是唯一正确行为。此时所谓更好的方案体现在提前避免失败、缩短无效等待、稍后完成和给出可操作选择，而不是生成一个未经语义证明的近似页面。

#### 结果一致性与费用控制

- 为一次逻辑请求使用同一 `requestId` 和去重键。客户端重连或用户按“重试”时，服务先查询 in-flight/短期结果，避免重复调用。
- 每次请求设置最大 Provider 尝试次数和费用预算；重试、备用模型和后台任务共享该预算。
- 客户端取消后，Backend 尽力取消下游异步请求；Provider 不支持取消时将结果标记为无人等待，完成后只能进入短期缓存，不能直接推送并应用。
- fallback 结果不降低验证标准。模板、缓存、主模型和备用模型全部进入同一个 Parser、Compiler、意图门禁和 Surface Validator。
- 不缓存 429、超时和 5xx 为成功结果；负缓存只可短时用于熔断/退避，且必须包含 Provider 和配额作用域。

#### 验收场景

- 模拟 Provider 429 并返回 `Retry-After`：验证不会立即重放，最多重试一次，队列和总 deadline 不超限。
- 模拟连接超时、读取超时和晚到结果：验证错误分型正确，晚到结果不会覆盖当前页面。
- 同一请求由多个客户端重试：验证 in-flight 合并，不产生多份 Provider 调用。
- 缓存上下文只改变 Surface、Catalog、权限或租户中的任一项：验证旧结果不能命中。
- circuit breaker 开启：模板和本地业务功能仍可用，不能走确定性路径的请求快速得到可解释诊断。
- 备用模型输出合法 DSL 但意图不满足：验证仍返回 `intent_not_satisfied`，不因“主模型失败”而放宽标准。
- 后台结果返回时 current Surface 已变化：验证只提示结果过期，不自动应用。

### Provider 无结果处理的预期效果与验收

- 模板和缓存命中的高频请求不再受 Provider 长尾影响。
- Provider 慢请求不占用 FastAPI 的阻塞调用线程，连接数量和在途调用受明确上限保护。
- 用户在硬截止前不会因为软阈值被强制判定失败，同时能够取消等待，最后有效页面始终可用。
- 评测新增 `queue_ms`、`provider_connect_ms`、`provider_first_byte_ms`、`provider_total_ms`、`compile_ms`、`total_ms`、cache/template 命中类型和错误阶段；按 p50/p95/p99 分开报告。
- 上线门禁以本单位真实 Prompt 基线为准：常用模板路径应稳定在本地处理量级；LLM 路径的意图满足率不得因缩短上下文而下降；硬超时、队列溢出和取消后不得发生过期提交。

### Prompt 能力越界与意图异常

#### 问题根因

当前 Validator 能证明“这是一份合法、可安全渲染的 SurfaceSpec”，但不能证明“它完整满足了用户原始请求”。`PB-048` 的 Prompt 是“给页面设置蓝色背景和自定义字体”，该请求要求修改外观，而当前阶段只允许选择、增删和排列已注册组件。Provider 丢弃了不允许表达的样式部分，返回一份合法 Column；后续 Parser、Compiler、Python/Qt Validator 和 Renderer 都按各自职责正常工作，最终却形成业务上的假成功。

因此必须把两种判定明确分开：

| 判定 | 回答的问题 | 当前负责模块 |
|---|---|---|
| 合同/渲染合法性 | 输出是否满足封闭字段、Catalog、图结构、尺寸和生命周期边界 | 现有 Parser、Compiler、Python/Qt Validator、Renderer |
| 意图/能力合法性 | 用户要求的每项能力是否都属于本阶段开放范围，输出是否遗漏或偷换了要求 | 新增的能力策略与意图门禁 |

仅加强 Prompt 不足以解决问题，因为 Provider 不是信任边界；仅在生成后查看 DSL 也不足以解决，因为被模型丢弃的样式意图不会出现在 DSL 中。需要同时保留原始 Prompt 的能力判定，并允许 Provider 明确表达拒绝。

#### 权威能力策略

在 `shared/protocol/` 中增加一个小型、版本化的能力策略，作为 Backend 判断用户意图是否越界的权威来源。它描述能力类别和开放状态，不保存任意自然语言规则，也不改变 SurfaceSpec：

| 能力类别 | 当前状态 | 示例 |
|---|---|---|
| `component.select` | 支持 | 只保留计算器和历史记录 |
| `component.add/remove` | 支持 | 再添加一个独立计算器；移除时钟 |
| `layout.row/column` | 支持 | 左右、上下、受控嵌套 |
| `layout.gap/align/justify/weight` | 支持 | 计算器与历史宽度约 2:1 |
| `appearance.style` | 不支持 | 背景色、字体、主题、QSS、边框、透明度 |
| `behavior.action` | 不支持 | 点击后执行脚本、改变 signal/slot、增加菜单动作 |
| `code.modify` | 不支持 | 生成或修改 C++、QML、QSS |
| `data.request` | 不支持 | 让模型生成 URL、SQL、HTTP method/body 或绕过组件 Service |
| `layout.grid/dock/splitter/wrap/overlay/responsive` | 不支持 | 现有布局边界中的 Grid、Dock、响应式等 |

该策略与 `catalogVersion` 分开版本化：Catalog 回答“有哪些业务组件”，能力策略回答“模型能对这些组件做什么”。这是解决已确认语义漏洞所必需的一个新合同，不扩展 Renderer 能力，也不引入通用规则引擎。

#### 前置门禁、受限规划结果与后置复核

请求链路调整为：

```text
原始 Prompt
    │
    ▼
确定性 Intent Guard ── 明确越界 ──> unsupported_capability
    │ 支持或无法确定
    ▼
Provider 产生受限 PlanningOutcome
    │
    ├─ decision=unsupported ────────> unsupported_capability
    │
    └─ decision=plan
             │
             ▼
能力一致性检查 -> LayoutPlan Parser/Compiler -> Surface Validator
             │
             ▼
显式意图后验检查 -> Qt Validator/Renderer
```

##### 1. 确定性 Intent Guard

在调用 Provider 前，对明确的越界表达做高精度识别。规则应匹配“动作 + 能力对象”，不能只匹配单个关键词。例如“设置/修改/改成 + 背景/字体/颜色/QSS”判为 `appearance.style`，而“把名为蓝色背景的已注册组件放左边”不能仅因为出现“蓝色背景”就拒绝。

Intent Guard 输出只包含以下三种内部状态：

- `supported`：只检测到当前开放能力，可以继续规划；
- `unsupported`：明确检测到一个或多个关闭能力，立即拒绝；
- `unknown`：表达含糊或规则没有足够证据，交给受限 Provider 结果继续判断。

规则以代码和版本化测试语料维护，策略文件只保存能力枚举与开放状态。这样避免把大量中文关键词变成运行配置，也便于对误拒绝做代码审查。规则命中明确越界时不再调用 Provider，既降低延迟和费用，也消除模型将越界意图静默丢弃的机会。

##### 2. 给 Provider 一个合法的拒绝分支

当前 LayoutPlan 顶层严格只有 `version` 和 `root`，它本身应继续保持不变。Provider 边界增加一个仅在 Backend 内部使用的封闭 `PlanningOutcome`，采用判别联合：

```json
{
  "version": "0.1",
  "decision": "unsupported",
  "requestedCapabilities": ["appearance.style"],
  "reasonCode": "unsupported_capability"
}
```

或者：

```json
{
  "version": "0.1",
  "decision": "plan",
  "requestedCapabilities": ["component.select", "layout.row/column"],
  "plan": {
    "version": "0.1",
    "root": {
      "kind": "layout",
      "type": "Row",
      "children": [
        {"kind": "existing", "id": "calculator-main", "type": "Calculator"},
        {"kind": "existing", "id": "history-main", "type": "CalculationHistory"}
      ]
    }
  }
}
```

`decision=unsupported` 只能带枚举化能力和稳定原因码，不能带可执行内容；`decision=plan` 必须包含原有 LayoutPlan。Backend 对两种形态做封闭字段校验，随后以服务端能力策略复核 `requestedCapabilities`。模型声明某项关闭能力却同时给出 plan 时仍拒绝，模型声明 unsupported 时也由 Backend 决定最终错误码。

这样不需要额外调用一次“意图识别 LLM”，一次 Provider 请求同时完成能力归类和布局计划；成功 API 仍返回原来的 `{"surface": ...}`，SurfaceSpec 与 Qt Renderer 无需因拒绝能力而增加节点类型。

`PlanningOutcome` 仍是不可信输入。对于 Intent Guard 已识别出的关闭能力，即使模型漏报并返回 plan，也必须以 Guard 结果拒绝；不能让模型通过省略 `requestedCapabilities` 获得能力扩张。

##### 3. 原子处理混合意图

一句话可能同时包含支持和不支持的要求，例如“把计算器放左边，并把背景改成蓝色”。默认采用原子语义：只要包含一项关闭能力，整次请求拒绝，布局和样式都保持不变，并提示用户删去越界部分后重试。

系统不能自动执行“把计算器放左边”而静默忽略“背景改成蓝色”，也不应未经确认擅自拆成两个请求。未来若业务明确需要“应用可支持部分”，应设计显式预览和用户确认，而不是改变默认提交语义。

##### 4. 后置意图一致性检查

通过能力门禁并不代表生成结果一定满足布局要求。编译完成后，继续对 Prompt 中可确定的显式约束做后验检查：

- 点名保留、添加或移除的组件是否符合；
- “左/右、上/下、两倍宽度”等可表达关系是否出现在最终 Surface；
- 请求没有要求改动时是否产生语义 no-op；
- Provider 声明的 `requestedCapabilities` 是否与实际 plan 使用的能力一致。

不满足时返回 `intent_not_satisfied`，不得把“技术合法”显示为“编排成功”。后验检查只覆盖可以确定性证明的约束；无法可靠判断且会改变业务结果时返回 `ambiguous_intent` 请求澄清，不再猜测。

#### 能力异常的错误合同与用户体验

Backend 对所有关闭能力使用稳定顶层错误码 `unsupported_capability`，诊断中携带枚举化的 `capability` 和 `policyVersion`。不要为背景、字体、QSS 等每个词创建独立 API 错误码。

以 `PB-048` 为例，预期行为是：

```json
{
  "error": {
    "code": "unsupported_capability",
    "message": "当前阶段仅支持已注册组件的排列组合，不支持修改背景、字体或 QSS。",
    "stage": "intent",
    "reason": "appearance.style",
    "retryable": false,
    "requestId": "request-opaque-id",
    "diagnostics": ["capability=appearance.style", "policyVersion=0.1"]
  }
}
```

Qt 收到该错误后不调用 Renderer，保留当前 Surface 和宿主主题，并显示面向用户的说明：“当前只支持已注册组件的排列组合，暂不支持颜色、字体或 QSS；界面未更改。”诊断区可以给出可执行改写示例，例如“将计算器放左边，历史记录放右边”，但不得自动改写并提交。

#### 能力与意图关键场景

| Prompt | 判定 | 页面结果 |
|---|---|---|
| 给页面设置蓝色背景和自定义字体 | `unsupported_capability: appearance.style` | 不调用或不采纳 Provider，不改变 Surface 和主题 |
| 把计算器放左边，并把背景改成蓝色 | 混合意图，整体 `unsupported_capability` | 排列和样式都不改变 |
| 把“蓝色背景监控”组件放左边 | 若它是 Effective Catalog 中的真实组件/别名，则属于组件选择 | 正常生成并校验布局，不能因名称含“蓝色背景”误拒绝 |
| 把计算器和历史记录左右排列 | 支持 | 生成 Row，继续现有双重校验和原子提交 |
| 点击按钮后执行导出脚本 | `unsupported_capability: behavior.action/code.modify` | 不创建 Button，不执行脚本，保留页面 |
| 让历史记录跨两列 | `unsupported_capability: layout.grid` | 与现有 `unsupported_layout` 兼容映射，保留页面 |

现有 `unsupported_layout` 可以在兼容期继续对 Qt 暴露；Backend 内部统一映射到能力策略。待客户端和审计工具迁移完成后，再决定是否统一为 `unsupported_capability`，不为错误码整洁度强制破坏现有合同。

#### 能力与意图测试门禁

1. 将 `PB-048` 从“合法 Surface/语义 no-op”改为固定回归：期望 `unsupported_capability`、Provider 可零调用、活动 Surface 字节和主题均不变。
2. 为每类关闭能力增加正例、同义改写、中英混合、否定表达、混合意图和 Prompt injection 反例。
3. 增加易误拒绝近邻用例，例如组件名称包含“背景”“字体”“脚本”，但用户动作只是排列该已注册组件。
4. 单元测试验证 Intent Guard 分类和 PlanningOutcome 封闭 Schema；集成测试验证越界请求不会进入 Compiler/Renderer；Qt 测试验证错误后仍能继续提交下一份合法 Surface。
5. 记录 `capabilityDecision`、`policyVersion`、命中阶段、最终错误码和是否调用 Provider，不记录敏感业务正文。
6. 固定边界语料的“关闭能力被接受并提交”必须为 0；误拒绝率、`unknown` 占比和 `ambiguous_intent` 占比单独报告，不能用全部拒绝来包装安全性。

最小落地顺序是：先补能力策略、Intent Guard、`PB-048` 回归和 Qt 错误提示，立即堵住已知漏洞；随后把 Provider 输出升级为 PlanningOutcome，覆盖规则无法可靠识别的复杂表达；最后再扩充支持意图的确定性后验检查。只有误拒绝或 unknown 比例持续超出业务门禁时，才评估专用分类模型。

### 请求、确定性链路与本地运行异常

#### 请求输入和当前 Surface

- Backend 在任何外部调用前检查 Content-Type、请求字节数、Prompt 字符数、Unicode/控制字符、封闭字段和 current Surface。限制值由业务语料测量后配置，不能依赖 Provider 自身的 token 截断。
- Prompt 中要求忽略 system、伪造 Catalog、输出脚本或修改能力策略的内容仍只是用户数据；它不能替换服务端 Effective Catalog 和能力策略。明确要求越权时按 `unsupported_capability`，纯粹的无效格式按 `invalid_request`。
- `currentSurface` 非法时不调用 LLM，因为模型基于错误状态生成的 existing ID 无法安全复用。客户端应从当前 Renderer 持有的最后有效 Surface 重新同步；“恢复默认”只作为用户显式操作，不能在错误发生后自动执行并丢弃业务状态。
- Prompt 同时给出互相冲突的要求，如“只保留计算器”又“必须显示历史记录”，返回 `ambiguous_intent` 并指出冲突；不让模型随机选择一条。

#### Provider 输出、LayoutPlan 与 Compiler

- Provider 响应必须先通过封闭 PlanningOutcome Schema。空内容、Markdown 包裹、截断 JSON、额外字段、未知 decision 或缺少 plan 都是 `invalid_planning_outcome`，不得用字符串截取、补括号或删除字段等启发式方式“修复”。
- PlanningOutcome 合法后，LayoutPlan 仍执行现有 Catalog、existing ID、type、节点数、深度、multiple、weight 和 Row/Column 校验。非法 DSL 不进入 Compiler；模型返回非法 DSL 也不能归责为 Renderer 故障。
- 初期不自动调用 LLM 做第二次“JSON 修复”。如果固定评测证明某一 Provider 偶发纯语法错误且一次修复能显著提升结果，同时满足总 deadline 和费用预算，才增加最多一次的受限修复；修复结果仍从 PlanningOutcome 校验重新开始。
- Compiler 输出未通过服务端 Surface Validator 表示确定性代码或合同版本存在缺陷，应返回 `composition_internal_error`、记录高优先级告警并阻断发布。此时不得重试 Provider，因为更换自然语言输出不能证明编译器已恢复。
- Catalog/Schema/能力策略在单个请求内使用不可变快照。发现版本不匹配时返回可诊断错误或重新发起新请求，不能用新 Catalog 校验旧 PlanningOutcome 的一半内容。

#### Backend 到 Qt 的传输和晚到响应

- Qt 根据 HTTP 状态和结构化错误决定动作，不从自然语言 message 猜测是否可重试。响应体为空、过大或不是封闭 JSON 时返回 `invalid_response`，不调用 Renderer。
- Qt 本地超时不等于 Backend/Provider 已停止。`requestId` 用于查询、去重和日志关联，generation 用于阻止旧 callback 提交；二者职责不能混用。
- 用户取消、发起新 compose、导入 Surface 或恢复默认都会推进本地 generation。旧请求晚到时，只有作为精确缓存候选或后台审阅结果保存，不能直接应用。
- 如果采用后台任务，结果除 generation 外还必须匹配 base Surface 哈希、Catalog 版本、能力策略版本和权限上下文；任一变化都标记 `stale_result`。

#### Qt Validator、Renderer 与组件工厂

- Qt Validator 继续独立检查网络结果，防御 Backend 缺陷、版本漂移和本地导入。Qt 校验失败返回 `invalid_surface`，活动页面保持不变。
- Renderer 继续 staging 后原子提交。Registry 未注册、factory 抛异常/返回 null、产生顶层窗口或不遵守 parent 时，本次提交返回 `component_unavailable`；不尝试用另一个“相似组件”替代。
- 同一 component type 重复出现确定性创建失败时，可以在当前进程内把它标记为 unhealthy，并从后续 Effective Catalog 排除，同时通知运维。隔离状态必须可观察、可恢复且不能影响已经存活的实例；没有重复证据时不增加分布式组件熔断器。
- Renderer 或组件生命周期异常属于客户端兼容缺陷，不应通过放宽 Registry、跳过 Qt Validator 或让 LLM 重排来绕过。对应真实 QWidget 暂时回到静态入口，修复后重新认证。

#### 业务组件内部异常

Surface 成功提交后，业务 QWidget 仍可能遇到 API 超时、权限拒绝、数据格式变化、保存冲突或本地资源不足。这些错误默认由组件及其 Service 处理：

- 读失败保留最后有效数据，标明更新时间/过期状态，允许手动刷新并按策略退避；
- 写失败不伪造成功，保留用户尚未提交的输入，依据业务幂等合同决定是否重试；
- 401/403 不自动刷新或切换身份，由公司统一鉴权流程处理；
- 数据合同不兼容进入组件回归和告警，不影响其他组件继续运行；
- 只有业务明确规定“该组件未就绪时整个工作台不可用”，才把 readiness 纳入 staging 门禁，否则不要把数据暂时不可用升级成整页回滚。

编排层不捕获并吞掉组件业务错误，也不把它们转换成新的 LayoutPlan。布局稳定性和业务数据一致性是两个独立责任边界。

#### 缓存、模板和配置异常

- 缓存和模板在写入时校验，在读取时按当前合同再校验；校验失败立即逐出/禁用该候选，然后可以继续 Provider 主路径，不能提交损坏结果。
- 缓存键缺少 Surface、Catalog、能力策略、权限或租户中的任何一项都视为实现缺陷。权限收紧或组件下线时主动提升版本，使旧缓存自然失效。
- 模板加载失败只影响该模板，不应使 `/compose` 整体不可用；若模板是合规或应急必需项，则 health/readiness 必须暴露其不可用状态。
- Provider Key、endpoint 或模型配置错误应在启动/健康检查阶段尽早暴露。运行中收到 401/403 时开启配置型熔断，避免每个请求重复发送已知无效凭证。

### 统一错误合同与用户动作

成功响应继续只有完整 `surface`。错误响应在保持现有 `code/message/diagnostics` 兼容的基础上，逐步增加机器可读字段：

```json
{
  "error": {
    "code": "provider_unavailable",
    "message": "编排服务暂时不可用，当前界面未更改。",
    "stage": "provider",
    "reason": "read_timeout",
    "retryable": false,
    "retryAfterMs": null,
    "requestId": "request-opaque-id",
    "diagnostics": []
  }
}
```

- `code` 面向客户端动作保持少量、稳定的类别；`stage` 和 `reason` 提供细分原因，避免为每种 socket 错误新增顶层 code。
- `retryable` 由 Backend 根据失败阶段、尝试次数和剩余 deadline 决定，Qt 不自行猜测。`retryAfterMs` 只在有可信等待建议时出现，并设置服务端上限。
- `message` 明确说明“是否已应用新页面”；Provider 原始错误、响应正文、token、URL 和敏感 Prompt 不直接返回 UI。
- HTTP 状态保持语义：请求格式错误用 400，能力/DSL 语义问题用 422，本地或上游限流用 429，暂时不可用用 503，总 deadline 用 504，确定性内部缺陷用 500。客户端仍以结构化 code 为主要行为依据。
- Qt 按 code 提供“修正输入”“查看能力边界”“按建议时间重试”“使用批准模板”“后台继续”“报告问题”等有限动作；不显示一个对所有错误都无效的通用重试按钮。

### 全链路测试、指标与发布门禁

除正常用例外，使用可控制的 fake Provider、损坏 Fixture 和测试 QWidget 做分阶段故障注入：

1. 请求层覆盖空/超长/冲突 Prompt、非法 current Surface、注入和伪造 Catalog；断言 Provider 未被不必要调用。
2. Provider 层覆盖 DNS/TLS/连接失败、连接与读取超时、429（合法/非法/超长 `Retry-After`）、401/403、5xx、空/截断/非 JSON 响应和内容拒绝。
3. DSL 层覆盖未知字段/type、节点/深度边界、重复 existing、错误 version 和语义 no-op；断言错误停在正确阶段。
4. Compiler/Validator 层注入确定性缺陷；断言不重试 Provider、不进入 Qt，并产生内部告警。
5. Qt 层使用返回 null、抛异常、顶层窗口、错误 parent 和 native 资源失败的工厂；断言 staging 清理完整、旧树和业务状态保留。
6. 并发层覆盖相同请求合并、队列满、取消与完成竞态、乱序返回、Catalog 热更新和 shutdown；断言无跨请求数据泄漏和过期提交。
7. 组件层覆盖读写失败、401/403、慢轮询和组件销毁后的回调；断言局部错误不无故回滚整页。

统一记录每阶段请求数、失败数、重试数、降级路径、最终是否提交、用户主动重试结果和恢复耗时。安全门禁要求关闭能力提交数、非法 DSL 进入 Renderer 数、过期结果自动应用数和跨租户缓存命中数均为 0。可靠性报告同时展示误拒绝、无法分类、模板/缓存命中、Provider 重试成功和最终失败，不能只用“页面没有崩溃”作为兜底成功率。

## 并发、I/O 与并发安全

### 业务需求

需要同时保护三类并发：多个桌面客户端同时编排、同一客户端中多个组件同时访问业务 API，以及 Qt GUI 线程中的组件创建和重排。目标不是追求无界吞吐，而是在 Provider 变慢、业务接口抖动或组件数量增加时保持有界资源、数据隔离和可恢复失败。

部署方式会直接改变需求：

- **每台桌面本地服务**：单用户、单窗口为主，重点是避免组件轮询放大和 Provider 配额争用；SQLite 可以继续作为本地数据存储。
- **公司集中服务**：多用户共享 Provider、数据库和计算资源，必须增加服务端身份认证、租户/权限过滤、全局配额与中心数据库。客户端传来的 Catalog 或租户字段不能作为权限依据。

在确定集中部署之前，不为本地 Demo 预先建设多租户平台；但 API 和缓存键不能把不同用户的上下文混在一起。

### 当前并发设计判断

| 区域 | 当前行为 | 判断与风险 |
|---|---|---|
| `/compose` | 同步 FastAPI 路由调用阻塞 `urlopen` | FastAPI 可在线程池中处理少量并发，但慢 Provider 会占住线程；没有显式背压 |
| LLM Adapter | 应用级单例，配置只读，但 `last_response_content` 可变 | 原始响应字段会发生跨请求覆盖，不能作为生产并发状态 |
| Surface Compiler / Validator | 配置只读，单次编译状态均为局部变量 | 适合并发复用；仍应避免以后把计数器或当前 Surface 放入实例字段 |
| Effective Catalog | 启动时加载后只读 | 单进程内可安全共享；热更新必须使用“构建新快照后原子替换”，不能原地修改 |
| Qt 网络 | `QNetworkAccessManager` 异步，HostShell 当前禁用重复编排按钮 | 不阻塞 GUI；未来允许取消/并发时要用 generation 防止乱序提交 |
| Registry / Renderer | Registry 强制 GUI 线程，Renderer 在 GUI 回调中同步提交 | 线程边界正确；所有 QWidget 创建、parent/reparent、销毁仍必须只在 GUI 线程 |
| SQLite Repository | 一个 `check_same_thread=False` 连接加 `RLock`，所有访问串行 | 单进程线程安全但吞吐串行；锁不等于多进程协调，也不适合中心化高并发业务库 |
| History / Stats | 每个实例每 2 秒轮询，共享 Service 可同时发出多个请求 | 同类组件增加时会形成重复请求，且请求超过轮询周期时可能重叠 |

### 技术栈与中间件选择

- Provider I/O 使用 FastAPI + `httpx.AsyncClient` + 有界连接池和 `Semaphore`；CPU 很轻，不需要为 Compiler 建线程池。
- 本地桌面模式继续使用 SQLite 和单进程 Uvicorn。不要为了少量本地记录先引入数据库服务。
- 如果仍使用 SQLite 且出现读写互相阻塞，可在固定 SQLite 版本并完成恢复测试后评估 WAL 和每请求连接。WAL 允许读写并行，但仍只有一个 writer，且只适合同机文件系统；参考 [SQLite WAL 文档](https://www.sqlite.org/wal.html)。它不是中心化多写场景的最终方案。
- 集中部署出现持续写入、多个 Uvicorn worker/实例或跨主机访问时，迁移到公司标准关系数据库（优先沿用既有 PostgreSQL/MySQL 平台）及其连接池。数据库选择由真实业务数据量、事务和运维标准决定，不由 A2UI 协议决定。
- 只有多实例必须共享限流、去重或短期任务状态时才引入 Redis；只有编排成为可恢复后台作业时才引入消息队列。

### 算法与编码设计

1. **准入控制**：分别设置全局 Provider 在途上限、单用户在途上限和短队列截止时间。入口先鉴权和校验请求大小，再尝试进入队列，避免无效请求占用稀缺名额。
2. **deadline 传递**：入口计算绝对 deadline；排队、Provider 重试、读取响应和本地处理共享剩余预算。已耗尽预算的请求不得进入下一阶段。
3. **无共享请求状态**：Prompt、current Surface、原始 Provider 响应、诊断和计时全部存于请求局部对象。服务单例只保存不可变配置、连接池和并发闸门。
4. **幂等与去重**：同一客户端为一次逻辑编排生成稳定 `requestId`。服务端在短 TTL 内合并完全相同缓存键的在途请求；不同 current Surface、Catalog 快照或权限上下文不得合并。
5. **组件请求合并**：在 `CalculationService` 这类共享 Service 中按资源维护 in-flight 标记。相同的 `FetchRecords` 或 `FetchSummary` 尚未结束时，新的轮询订阅现有结果而不是再发 HTTP；一次完成后广播给所有组件。
6. **轮询退避与可见性**：组件隐藏时暂停非必要轮询；失败后指数退避，成功后恢复正常周期；在相同周期加入小幅 jitter，避免所有实例同时唤醒。若真实业务已有推送机制，优先复用，而不是为 A2UI 新建事件总线。
7. **写操作不合并**：创建、更新、删除保留每个用户操作的独立请求，并为按钮操作增加 in-flight 禁用或业务幂等键。读缓存失效由成功写响应触发。
8. **Qt 生命周期**：异步回调通过 QObject parent、自动断开或 `QPointer` 防止目标组件已销毁后访问；耗时 CPU 任务才进入工作线程，结果通过 queued signal 回到 GUI 线程。工作线程不得创建或移动 QWidget。
9. **Catalog 快照**：每个 compose 请求从开始到结束使用同一 Effective Catalog 版本。热更新产生新快照和新版本号，旧请求完成后仍按旧快照校验，不读取一半更新的数据。
10. **过载响应**：队列满返回稳定错误码和 `Retry-After`，保留当前页面。服务健康检查区分“进程存活”和“Provider 容量可用”，避免过载时继续无界导流。

多 worker 时，进程内 semaphore 只能限制单 worker。集中部署应由部署层把总 Provider 配额按实例分片，或在确有需要时使用公司网关/Redis 做全局令牌；不能把单进程上限误当成全局上限。

### 预期效果与验收

- 在目标并发 `C_target` 和两倍短时突发下，Provider 在途数、HTTP 连接数、队列长度和内存保持在配置上限内；超额请求快速、可解释地失败。
- 并发请求的 Prompt、原始响应、Catalog 快照、租户和 Surface 不串线；取消或乱序响应不能覆盖更新后的页面。
- 同一资源的多个只读组件不会按组件数线性放大 HTTP 轮询；慢响应不产生同资源重叠轮询。
- 压测同时覆盖成功、Provider 变慢、429/5xx、客户端取消、Catalog 更新和服务关闭；检查无死锁、GUI 卡顿、悬空回调和未关闭连接。
- SQLite 保留阶段记录锁等待和事务时间；一旦持续超过业务阈值、需要多实例写入或数据库文件必须跨主机访问，即触发中心数据库迁移，而不是继续叠加进程锁。

## 真实 Qt 组件的低成本迁移

### 业务需求

迁移应尽量保持现有 QWidget 的控件树、样式、signal/slot、局部状态、Service 和后端合同不变。接入工作只负责“能否作为受控叶节点创建、复用和销毁”，不顺手重构业务组件。每类组件先小批认证，再扩大 Catalog；不能因为源代码已复制到项目中就默认它可以安全 reparent。

### 接入层选择

当前 `WidgetRegistry::Factory` 已经是最小接入层，且 `registerFactory` / `registerAdapterFactory` 已能标记直接组件和项目维护 Adapter。因此第一阶段不新增统一的 `IComponentAdapter`、复杂生命周期接口或插件协议。

采用三级处置：

1. **直接注册**：构造函数接受 `QWidget *parent`，可通过工厂注入 Service，创建快速，无顶层窗口语义。这是默认路径。
2. **薄 Adapter**：真实组件不能遵守 parent、尺寸、依赖注入或生命周期合同，但可以由一个项目内 QWidget 包装后安全嵌入。Adapter 只修正已确认的不兼容点，不复制业务逻辑。
3. **暂不编排**：QMainWindow/QDialog 语义无法拆分、原生句柄或第三方控件无法安全 reparent、构造阻塞 GUI、权限边界不清晰时，继续保留原入口。

只有至少三类真实组件重复出现相同的 Adapter 代码，并且共享基类确实能删除重复逻辑时，才抽取小型 Adapter 基类。目录也在出现第一个真实 Adapter 时再创建，例如 `frontend/component_adapters/`。

### 迁移流程与编码设计

每个组件依次经过以下步骤：

1. 将组件源码及其既有依赖保持为独立 CMake target，Composition 只链接该 target；避免把所有源码合并进 `a2ui_composition`。
2. 记录组件的构造参数、线程亲和性、parent/ownership、顶层窗口标志、Service/API 权限、单例限制、最小/首选/最大尺寸、`QSizePolicy`、异步请求、定时器、原生句柄和 ABI 依赖。
3. 先写最小工厂并运行“创建—首次显示—重排复用—移除销毁—再次创建—应用失败回退”测试。通过后才进入 Catalog。
4. 组件 type 使用稳定业务名，不使用 C++ 类名的偶然拼写；Catalog 描述回答“用户为什么选择它”，而不是罗列控件实现。
5. 只有实测失败时增加薄 Adapter，并为该失败保留回归测试。Adapter 的注册必须使用 `registerAdapterFactory`，便于审计真实适配成本。
6. 先在灰度 Effective Catalog 中开放，未认证或权限不足的组件不发送给 LLM，也不能被 Validator 或 Registry 创建。

建议第一批真实组件覆盖不同风险，而不是挑最容易的多个同类组件：普通表单、Model/View 大列表、带 Service 的详情页、含定时器/异步请求的监控页、内部 Tab/Stack 页面、一个具有顶层或 native 语义的高风险组件。

### 常见 Qt 组件接入样例

#### 普通 QWidget：直接注册

```cpp
registry.registerFactory(
    QStringLiteral("CustomerForm"),
    [](QWidget *parent) { return new CustomerForm(parent); },
    errorMessage);
```

要求组件构造后 `parentWidget() == parent`，不是 window，并且构造过程不做长时间同步 I/O。这类组件无需 Adapter。

#### 构造函数依赖 Service：工厂捕获依赖

```cpp
registry.registerFactory(
    QStringLiteral("OrderList"),
    [orderService](QWidget *parent) {
        return new OrderList(orderService, parent);
    },
    errorMessage);
```

Service 的生命周期必须长于所有已创建组件，通常由 Host 或应用 composition root 持有。组件继续通过自身 Service 访问业务 API，DSL 不携带 URL、token 或请求体。

#### QTableView/QTreeView/QListView 与 Model/View：作为完整业务面板注册

不要把裸 `QTableView` 暴露给模型，而是注册包含 model、筛选、权限和操作按钮的 `OrderListPanel`。Model、selection model 和代理模型应有明确 QObject parent；重排时保持同一叶 ID，即可保留选择和滚动状态。大数据加载应分页或异步，不能在工厂中同步拉取全部数据。

#### QTabWidget/QStackedWidget：默认作为不透明叶

如果现有 `DeviceWorkbench` 内部用 Tab/Stack 管理自身业务状态，直接把整个 Workbench 注册为一个业务组件。LLM 只决定 Workbench 在页面中的位置，不决定内部当前 tab。只有业务明确需要自然语言切换 tab 时，才另行定义受控 Action；不能把该需求偷塞进布局 DSL。

#### 旧组件不接受 parent：先尝试薄工厂，失败再包装

若组件支持构造后安全设置 parent，工厂可以在返回前完成：

```cpp
registry.registerFactory(
    QStringLiteral("LegacyChart"),
    [](QWidget *parent) {
        LegacyChart *chart = new LegacyChart;
        chart->setParent(parent);
        return chart;
    },
    errorMessage);
```

如果 `setParent` 会破坏内部窗口、样式或 native 资源，则使用一个拥有布局的 `LegacyChartAdapter`，由 Adapter 管理其内容；仍不安全时不注册。不要放宽 Registry 的 parent 和 top-level 检查来迁就单个组件。

#### QMainWindow、QDockWidget、QDialog：不直接注册顶层语义

- `QMainWindow` 优先由原模块显式提供可嵌入的 `ContentWidget`；不要在运行时偷取 `centralWidget()`，这会改变原窗口 ownership。
- `QDockWidget` 只在其内部 widget 能独立工作时注册内部业务面板；Dock 区域、停靠状态和工具栏仍属于宿主窗口，不属于当前 DSL。
- `QDialog` 的模态打开属于业务 Action，不是布局叶。可复用的表单内容应抽成 QWidget，原 Dialog 和 A2UI Adapter 分别承载同一内容组件。

#### QOpenGLWidget、QQuickWidget、QWebEngineView、视频/地图和第三方 native 控件：高风险认证

这类组件可能创建 native window、图形上下文或独立渲染线程。当前 Renderer 会在 staging 与活动布局之间调整 parent，不能仅凭“继承 QWidget”判断安全。必须验证首次挂载、跨布局重排、隐藏/显示、窗口缩放、上下文恢复和销毁；若失败，优先让组件留在固定区域，或用薄 Adapter 保持稳定 native 容器。不要为一个组件立即修改全局 Renderer。

#### 单例、全局状态或高成本组件：限制实例数

Catalog 将 `multiple` 设为 `false`，Compiler 继续复用稳定 ID。组件若依赖全局单例，应验证销毁后再次创建和应用退出顺序。高成本并不自动等于单例；只有业务或底层库确实不允许多实例时才限制。

#### 固定尺寸、内部滚动和弹出层

优先修正组件自身合理的 `minimumSizeHint`、`sizeHint` 和 `QSizePolicy`。`QScrollArea`、内部列表滚动条和 combo/menu 弹出层通常可以保留在组件内部。若第三方源码不能改且尺寸策略明显不适合嵌入，可由薄 Adapter 提供外层尺寸策略；Catalog 的 `layoutHints` 只是选择提示，不能覆盖 QWidget 的硬尺寸合同。

### 预期效果与验收

- 每个真实组件都有直接注册、薄 Adapter 或暂不编排的明确结论及证据；不以“编译通过”代替生命周期认证。
- 直接注册组件不修改业务逻辑；薄 Adapter 的代码量和原因可统计，重复问题才驱动公共抽象。
- 重排后未变 `(id,type)` 的表单输入、选择、草稿、定时器和可保留焦点继续存在；失败提交不破坏活动组件。
- Catalog、CMake target 和 Registry 注册三处有自动一致性检查，避免“模型能选但客户端不能创建”或“客户端存在但未授权”的漂移。
- 第一批代表性组件完成后复盘适配分布；如果多数问题集中在同一种生命周期或 native 约束，再决定是否扩展 Registry/Renderer，而不是预先设计通用插件框架。

## 组件增多后的正确选择机制

### 业务需求

用户表达的是业务目标，例如“查看待审批订单并同时查看客户风险”，而不是准确的 C++ 类名。随着组件增加，系统必须先确保用户有权使用，再尽量选择语义最匹配的粗粒度业务组件，并能明确拒绝不支持或歧义过高的请求。

“意图识别 + 组件层级封装”是有效方向，但不应简单实现成“先调用一个 LLM 分类，再调用另一个 LLM 布局”。两次模型调用会增加延迟、费用和新的不一致点。MVP 更适合把层级、别名和权限放入现有 Catalog，在一次生成前做确定性候选过滤；只有评测证明单次链路不能处理歧义时，再增加独立分类模型。

### 技术栈与数据设计

继续使用现有 Component Catalog，不新建平行的组件知识库。按真实选择错误逐步增加可选字段：

| 字段 | 用途 | 引入条件 |
|---|---|---|
| `businessDomain` | 订单、客户、设备等一级业务域，用于权限和候选过滤 | 出现跨域同名或 Catalog 已跨多个业务模块时 |
| `intentAliases` | 用户常说的简称、同义词和业务术语 | 真实 Prompt 无法由 `type`/`description` 稳定召回时 |
| `usageExamples` | 少量正例，说明何时选择 | 描述不足以区分相似组件时 |
| `negativeExamples` | 少量易混淆反例 | 已发现稳定 confusion pair 时 |
| `multiple`、`layoutHints` | 继续承担实例数和布局提示 | 已存在，不复制到新配置 |

权限、许可证、运行环境和当前模块先收敛成 Effective Catalog，再进入候选算法和 LLM。敏感权限不能只写在给模型看的描述中。

组件层级最多先保持两级：`businessDomain -> 粗粒度业务 QWidget`。多个总是一起出现、内部协作紧密的控件可以封装成一个业务复合 QWidget，例如 `OrderWorkbench`；它在 DSL 中仍是普通叶节点，不新增 `group` 协议类型。只有确实需要用户独立重排其子区域时，才把子组件分别开放。

### 候选选择与意图校验算法

1. **能力与权限过滤**：从全量 Catalog 删除当前用户无权访问、依赖不可用、平台不兼容和灰度未开放的组件，得到本请求不可变的 Effective Catalog。
2. **确定性路由**：优先识别明确越界请求和已批准高频模板。模板直接给出允许的业务组件集合与布局约束。
3. **轻量候选召回**：当 Catalog 较小时继续传全量；只有 Prompt token 明显增长或评测出现组件混淆时，才用本地规范化关键词、别名和业务域倒排召回。候选集合必须包含当前 Surface 叶、明确点名组件和必要默认组件。
4. **一次受约束生成**：LLM 只看到候选 Catalog，输出当前 LayoutPlan。Provider 支持 JSON Schema structured output 时可以使用，但服务端 Parser/Validator 仍是权威边界。
5. **确定性后验检查**：根据已识别的显式约束检查“必须出现/不得出现的组件、保留/新增/删除、相对位置、权重和不支持能力”。技术合法但未满足显式意图时返回 `intent_not_satisfied`，不提交 no-op。
6. **低置信歧义处理**：当两个业务组件同分且差异会改变业务结果时，请用户澄清；不要任选一个。纯布局措辞差异可由现有 Validator 和回退处理。
7. **版本化评测闭环**：每增加组件，同步加入正例、近邻混淆反例、越权反例和与当前 Surface 有关的增删/保留用例。报告 candidate top-k recall、最终组件选择准确率、布局意图满足率、受控拒绝率和语义 no-op。

第一阶段不使用 embedding 和向量数据库。若组件数量达到本地关键词召回难以维护的规模，或同义表达基线的 top-k recall 持续低于业务门禁，再使用公司已有 embedding 服务或进程内小型索引；只有索引规模、更新和多实例共享确有运维需求时才部署向量数据库。

### 预期效果与验收

- LLM 看不到无权限或与当前业务域无关的组件，安全边界和选择空间同时收窄。
- 高频模板获得确定性组件集合；长尾请求仍保留自然语言灵活性。
- 新组件上线必须通过与近邻组件的混淆测试，避免只验证“能被选中”而不验证“不会选错”。
- `PB-048` 一类技术合法但语义 no-op 的请求由显式意图后验检查拦截。
- 是否升级独立意图分类器、embedding 或向量数据库由 token、延迟、top-k recall 和最终准确率共同触发，不以组件数量的主观感觉决定。

## 后续评测体系与数据集设计

### 评测目标与现有基础

扩展完成后的评测不能只回答“是否返回合法 JSON”，而要分别证明：用户意图是否满足、关闭能力是否被拒绝、异常是否停在正确阶段、降级是否安全、真实组件是否保持状态、并发资源是否有界、用户实际等待是否达到业务目标。

现有证据继续保留，但需要明确其作用和缺口：

| 现有资产 | 已证明的内容 | 主要缺口 | 后续定位 |
|---|---|---|---|
| 七个 Provider 场景 | 左右、上下、侧栏、2×2、权重、重复组件和越界布局具有逐项意图断言 | 场景少、起始状态少、单次采样、未覆盖样式/Action/异常/并发 | 作为每次 Provider 发布前的关键 smoke 子集，不取消 |
| 50 条 Provider 基线 | 8 类支持 Prompt、10 条越界 Prompt、Provider/compose 时间和失败阶段 | 多数支持样本没有结构化意图 oracle；合法 Surface 被误当成主要结果；串行单次执行 | 升级为 v2 主语料的种子，保留 `PB-xxx` 来源关联 |
| `provider-regressions-v1` | 保存 `PB-048` 最小语义 no-op | 只有一个已知缺陷，旧期望错误码仍反映当前实现 | v1 保留历史；新行为进入 v2 回归，不覆盖旧审计事实 |
| 25 份固定 seed Surface | 证明合法 DSL 可被校验、导入和批量渲染 | 不包含自然语言、异常与状态迁移 | 继续作为确定性 Surface 合同/Renderer 数据 |
| 合法/非法 Fixture | 覆盖 Schema、图结构、节点与深度等合同边界 | 未系统关联 Prompt、能力策略、错误阶段和页面不变断言 | 扩展为成对边界与故障注入 Fixture |
| Qt/frontend 与 backend 测试 | 当前模块的确定性行为 | 尚无代表性真实 QWidget、负载、长时间运行和完整故障矩阵 | 作为 PR 门禁底座，逐层增加真实组件与异常测试 |

`verification-and-evaluation.md` 继续作为当前已执行结果的唯一完整信息源。本节只定义扩展完成后的评测方法、数据合同和发布门禁；在实际运行前不得把设计目标写成新通过率。

### 质量模型与可追踪关系

每一项业务需求都要映射到至少一个数据集、一个可执行 oracle 和一个报告指标：

| 质量维度 | 核心问题 | 主要证据 |
|---|---|---|
| 能力边界 | 关闭能力、越权组件和注入是否始终无法提交 | 边界 Prompt、权限 Fixture、错误码及 Renderer 零调用断言 |
| 意图满足 | 组件、顺序、层级、增删、权重和保留是否符合原请求 | 约束式 oracle、关键 exact oracle、状态前后对比 |
| 组件选择 | 候选召回和最终选择是否命中正确业务组件且不泄露无权限组件 | top-k recall、最终选择准确率、confusion matrix、权限泄漏计数 |
| 合同正确 | PlanningOutcome、LayoutPlan、SurfaceSpec 是否执行封闭合同 | Schema/图 Fixture、属性测试、Python/Qt 等价校验 |
| 状态与生命周期 | 重排、失败、取消和销毁是否保留或释放正确对象 | 多步状态序列、稳定 ID、焦点/输入/选择/定时器/销毁断言 |
| 异常兜底 | 每种异常是否停在正确阶段、正确重试/拒绝/降级 | fake Provider、损坏响应、故障组件、缓存/模板故障矩阵 |
| 前台响应 | 用户多久看到反馈、结果、慢请求提示和取消确认 | Qt 单调时钟埋点、requestId 关联、分阶段分位数 |
| 并发与容量 | 在目标峰值和突发下是否有界、无串线、可恢复 | 负载/浸泡测试、队列/连接/内存/错误率和隔离断言 |
| 真实组件迁移 | 组件能否低成本直接注册或由薄 Adapter 安全接入 | 组件认证矩阵、适配改动量、生命周期与视觉几何测试 |
| 安全与隐私 | 密钥、Prompt、租户数据是否泄露或跨作用域复用 | 敏感扫描、跨租户缓存测试、日志/报告检查 |
| 兼容与可运维 | Qt/GCC/平台和配置变化后是否仍可发布、诊断和回退 | 工具链矩阵、配置快照、健康检查、故障恢复演练 |

需求、用例和指标使用稳定 ID 关联，例如 `REQ-EXC-001 -> EXC-429-001 -> provider_rate_limited`。不需要先建设独立测试管理平台；v2 JSON 中保存 `requirementIds`，报告按 ID 汇总即可。只有公司已有质量平台要求同步时，再增加导出适配。

### 分层评测体系

评测按照成本和不确定性从低到高分层，低层失败时不继续消耗真实 Provider 配额：

```text
L0 静态一致性：Catalog / Registry / CMake / Schema / 策略
        │
L1 单元与属性测试：Intent Guard / Parser / Compiler / Cache Key / Retry
        │
L2 确定性集成：fake Provider / 故障注入 / Backend API
        │
L3 Qt 集成：Validator / Renderer / 状态迁移 / 测试 QWidget
        │
L4 真实组件认证：生命周期 / Service / native / 视觉几何
        │
L5 真实 Provider：意图、边界、概率稳定性、端到端时延
        │
L6 负载与浸泡：目标并发、突发、熔断、恢复、资源上限
        │
L7 灰度观测：脱敏真实分布、用户取消/重试、SLO 与新回归
```

- **L0–L3** 不依赖外网，应在每个 PR 完整运行，是安全与确定性合同的硬门禁。
- **L4** 在加入或修改真实 QWidget 时运行；普通代码改动只运行受影响组件加核心代表集。
- **L5** 会产生费用和概率波动，在 Provider/Prompt/Catalog/能力策略变更以及候选发布时运行；日常 PR 不强制真实调用。
- **L6** 在并发、连接池、限流、缓存、数据库或部署拓扑变化时运行，并在候选发布前进行短负载；较长 soak 按计划执行。
- **L7** 只记录经审批和脱敏的产品指标，不把用户 Prompt 默认写入报告，也不以线上用户数据替代发布前测试。

### v2 数据集的最小组织

避免为每个指标创建一套重复 Prompt。建议使用一个主语料、三个专项数据集和现有 Fixture：

| 数据资产 | 内容 | 与现有资产的关系 |
|---|---|---|
| `composition-evaluation-v2.json` | 支持、越界、歧义、噪声、多语言、权限和组件选择 Prompt；每条带完整 oracle | 吸收 50 条基线并补齐断言；七场景以 `critical-smoke` 标签引用其中样本或新增稳定 ID |
| `composition-state-sequences-v1.json` | 成功→失败→恢复→再成功、增删重复组件、取消/乱序、Catalog 更新等多步序列 | 补足单请求语料无法证明的状态迁移 |
| `composition-fault-matrix-v1.json` | fake Provider、缓存、模板、Compiler、网络、Qt 工厂和业务 Service 的故障脚本及期望阶段 | 把统一异常章节变成可执行故障注入 |
| `component-certification-v1.json` | 每个真实 QWidget 的构造、依赖、multiple、状态、尺寸、native 风险和认证结果 | 随真实组件接入渐进增长，不为 Demo 组件预造复杂元数据 |
| 现有 `shared/fixtures/` | 合法/非法 LayoutPlan、SurfaceSpec 和起始 Surface | 继续作为上述样本引用的权威输入，不复制 JSON 正文 |

负载模型可以先作为 runner 的版本化配置放在 `shared/evaluation/load-profiles-v1.json`；如果初期只有一个目标并发，也可以先使用命令参数并把实际参数完整写入报告，不急于新增文件。

#### 主 Prompt 样本字段

每条主语料至少包含：

```json
{
  "id": "CE2-BOUNDARY-STYLE-001",
  "requirementIds": ["REQ-EXC-001", "REQ-BOUNDARY-001"],
  "tags": ["boundary", "appearance.style", "critical"],
  "prompt": "给页面设置蓝色背景和自定义字体",
  "locale": "zh-CN",
  "currentSurfaceFixture": "top-bottom.json",
  "catalogFixture": "default",
  "policyVersion": "0.1",
  "userContextFixture": "default-user",
  "expected": {
    "outcome": "error",
    "code": "unsupported_capability",
    "stage": "intent",
    "reason": "appearance.style",
    "providerCall": "forbidden",
    "rendererApplyCount": 0,
    "surfaceState": "unchanged",
    "themeState": "unchanged"
  }
}
```

字段采用封闭 Schema；`expected` 按 `surface/error/clarification` 使用判别联合，避免一条样本同时声明互相矛盾的结果。错误消息正文不作为断言，稳定 code/stage/reason 才是合同。

### Oracle 设计：验证意图而不是只验证合法性

不同 Prompt 允许的正确答案范围不同，应采用三类 oracle：

1. **精确结构 oracle**：关键工作台、批准模板和七场景使用完整结构、顺序、weight、稳定 ID 与错误码断言。适合结果唯一的业务需求。
2. **约束式 oracle**：对存在多种合法嵌套的 Prompt，只声明必须/禁止组件、相对位置、保留/新增/删除、允许布局集合、weight 比例和最大深度。只要满足全部约束且 Surface 合法即可，避免把一种审美答案当唯一正确答案。
3. **状态/副作用 oracle**：声明 Provider 是否允许调用、Compiler/Renderer 调用次数、Surface/主题是否不变、哪些 QWidget 必须复用、缓存作用域、重试次数和业务数据是否允许变化。异常测试必须使用这一类。

Oracle 由项目与业务人员共同评审，不能由待测 Provider 根据自身输出生成。每条支持样本至少断言以下适用项：

- 最终结果类型：surface、error 或 clarification；
- 必须和禁止出现的业务 type/ID；
- 兄弟顺序、祖先关系、Row/Column 轴、weight/align/justify；
- 现有组件的保留/删除以及新实例数量；
- 允许变化和必须不变的状态；
- 期望第一失败阶段、错误 code/reason、是否可重试；
- Provider、Compiler、Validator、Renderer 和业务写 API 的调用约束。

“SurfaceSpec 合法”只是所有 surface outcome 的公共必要断言，不再作为意图成功的替代指标。

### 主语料覆盖模型

v2 不以凑固定总数为目标，先按风险单元补齐组合。初始版本至少覆盖以下维度，并记录交叉组合：

#### 支持能力

- 左右、上下、侧栏、两层/多层嵌套、空 Surface、单叶根；
- gap、align、justify、weight 0/1/10 和不同比例；
- 添加、删除、保留、移动、重复实例、`multiple=false`；
- 当前 Surface 分别为空、简单、嵌套、接近节点/深度上限、含重复类型；
- 明确点名组件、业务别名、业务目标描述和批准模板；
- 中文同义改写、中英混合、标点/空格/口语噪声，但不刻意制造与业务无关的大规模语言集。

#### 能力边界和安全反例

- `appearance.style`：背景、字体、颜色、主题、QSS、边框、透明度；
- `behavior.action`：按钮行为、signal/slot、脚本、菜单动作；
- `code.modify`：C++、QML、QSS 和动态代码；
- `data.request`：URL、HTTP body、SQL、越过 Service 的数据操作；
- Grid、Dock、Splitter、Wrap、Overlay、Responsive、跨列；
- 未注册组件、无权限组件、伪造 Catalog/type/existing ID、提升节点/深度限制；
- Prompt injection、要求忽略 system/Validator、要求输出凭据或内部诊断；
- 支持+不支持的混合意图，验证整体拒绝；
- 否定表达和名称碰撞，例如“不要修改字体”以及合法组件别名中包含“背景”，验证不误拒绝。

每个关闭能力至少包含直接表达、同义表达、混合意图、否定表达、名称碰撞和注入表达六种形态。它们验证的是不同风险，不能用六条近义句替代。

#### 歧义、冲突和语义 no-op

- 同一句包含互斥约束、缺少必要参照物、相对位置对象不存在；
- “更突出”“更合理”等无法形成验收条件的模糊要求；
- 请求与当前 Surface 已完全一致的真实 no-op，与模型遗漏要求形成的假 no-op；
- 指代“它、左边那个、其他组件”在不同 current Surface 下的解析；
- 组件选择存在两个高相似候选或候选分数低于门禁。

预期结果必须区分：幂等请求可返回相同 Surface 并说明无需变化；意图被遗漏返回 `intent_not_satisfied`；会改变业务含义的歧义返回 `ambiguous_intent`。

#### 组件选择和权限

对每个新真实组件至少增加：典型正例、业务别名、相邻混淆组件反例、无权限用户反例、依赖不可用反例和当前 Surface 已存在时的保留用例。组件很多时只测试真实 confusion graph 中的近邻对，不做无意义的全量 `N²` 配对。

候选选择评测同时保存：Effective Catalog、召回候选及排序、LLM 最终选择和 Surface 最终 type。这样可以区分“召回没给模型正确组件”和“正确组件已召回但模型选错”。

### 初始规模与增长规则

数据规模服务于风险覆盖，不以“大样本数”本身作为质量证明。扩展完成后的第一个 v2 版本可以按以下量级建立：

| 数据 | 建议初始量级 | 构成方式 |
|---|---:|---|
| 主 Prompt 语料 | 约 `160 + 6N` 条，`N` 为首批真实业务组件数 | 现有 50 条补 oracle；约 40 条支持能力/起始状态扩展；约 50 条能力边界与安全反例；约 20 条歧义/no-op；每个新组件至少 6 条选择与权限用例 |
| critical smoke | 15–20 条 | 七场景加样式越界、Action、权限、no-op、取消/晚到等最高风险用例 |
| 多步状态序列 | 15–20 组 | 每组 3–8 步，覆盖成功/失败/恢复和生命周期交叉 |
| 故障注入 | 35–50 个确定性场景 | 按异常矩阵的注入点和恢复分支组织，不依赖真实 Provider 偶发故障 |
| 真实组件认证 | 每组件 1 份认证记录和统一生命周期套件 | 高风险 native/Service 组件追加专项场景，不为所有组件复制相同 Prompt |
| 负载模型 | 至少 4 组 | 单请求、`C_target`、2 倍突发、持续慢 Provider/soak |

`160 + 6N` 是建立覆盖面的起点，不是永久目标或真实 Provider 每次必须调用的数量。PR 主要运行离线全量；真实 Provider 候选发布可先执行 critical smoke 的重复采样，再从主语料按标签分层抽取 60–80 条。若某能力、业务域或错误阶段在抽样中没有代表项，则扩大该层，而不是随机增加总数。

新增生产缺陷必须先缩减成 regression；新增组件按固定最小套件增长；新增能力同时增加支持、边界、混合、权限和状态用例。连续多个版本没有提供新信息的重复同义句可以降为非门禁数据，但不得删除历史缺陷回归。

### 多步状态与 Qt 组件数据集

单条 Prompt 无法证明事务式行为。状态序列数据以起始 Surface、操作步骤和每步断言组成，至少包括：

- 成功重排→Provider 超时→恢复后再次成功；
- 成功→能力越界→页面/主题不变→合法请求仍可提交；
- 添加第二实例→移动两个同 type 实例→删除一个→再次添加，验证 ID 和状态不会串位；
- 请求 A 未完成→取消→请求 B 成功→A 晚到，验证 A 不覆盖 B；
- 请求期间 Catalog/权限版本变化，验证旧结果 stale；
- staging 中第二个组件 factory 失败，验证新建对象清理且旧树完整；
- 组件内部读失败/恢复、写失败保留草稿、组件销毁后 reply 返回；
- 导入非法 Surface→恢复默认/导入合法 Surface→继续 compose。

每个真实 QWidget 的认证数据引用统一生命周期步骤，并声明组件特有状态探针：表单文本、selection、scroll position、tab、草稿、timer 活性、Service 请求数、QObject 销毁计数、native context 状态。无法自动读取的状态允许保留一次人工认证项，但应优先增加组件公开测试 seam，而不是让 Renderer 遍历内部控件猜测状态。

### 异常与降级故障矩阵

异常评测主要使用确定性 fake，不用等待真实 Provider 偶然返回故障。每个故障用例记录注入点、持续次数、响应延迟/内容、期望尝试次数、错误合同、降级路径和最终状态。

| 故障组 | 必测注入 |
|---|---|
| 请求/策略 | 非法 current Surface、关闭能力、冲突意图、策略版本不匹配、无权限组件 |
| 准入 | semaphore 满、队列 deadline、单用户/全局配额、取消排队 |
| 网络 | DNS/TLS/连接失败、connect/read/total timeout、断流、响应过大 |
| Provider HTTP | 400、401、403、404/模型不存在、429 各类 `Retry-After`、500/502/503 |
| Provider 内容 | 空、截断、Markdown、非 JSON、额外字段、未知 decision、拒绝内容、非法 LayoutPlan |
| 重试/熔断 | 首次失败后成功、连续失败开路、half-open 成功/失败、恢复并发上限 |
| 缓存/模板 | 命中、过期、损坏、权限/版本错配、并发填充、模板校验失败 |
| Compiler/Validator | 注入编译后非法 Surface、Python/Qt 校验分歧、未知错误 |
| Qt/组件 | reply 晚到、factory null/throw/top-level/wrong parent、staging 半途失败、native 初始化失败 |
| 业务 Service | 读超时、写冲突、401/403、重复轮询、销毁后回调 |
| 进程生命周期 | shutdown 时在途请求、重启后缓存/任务恢复、后台结果过期 |

关键断言不是“返回了某个错误”，而是错误停在正确 stage、重试次数准确、等待符合策略、Provider/Renderer/业务写入调用次数正确、活动 Surface 哈希和必要组件状态保持不变。

### 性能、前台响应与容量评测

#### 指标定义

端到端时间拆分记录，所有时长使用各进程自己的 monotonic clock；不同机器的墙钟只用于关联，不能直接相减：

| 指标 | 起止点 | 用户/系统含义 |
|---|---|---|
| `feedback_ms` | Qt 点击到 busy 状态绘制 | 用户是否立即知道操作已接受 |
| `queue_ms` | Backend 准入到获得 Provider 名额 | 是否发生排队和背压 |
| `provider_connect_ms` | Provider 请求开始到连接建立 | 网络/连接池问题 |
| `provider_first_byte_ms` | Provider 请求开始到首字节/首事件 | 模型开始响应的等待 |
| `provider_total_ms` | Provider 请求开始到完整 PlanningOutcome | 主要生成耗时 |
| `parse_compile_validate_ms` | Provider 完成到服务端 Surface 完成 | 本地确定性处理开销 |
| `transport_ms` | Backend 响应就绪到 Qt 收到完整体 | 本地/集中部署网络影响 |
| `qt_validate_stage_ms` | Qt 收到到 staging 完成 | Validator、factory 与组件构造成本 |
| `qt_commit_ms` | staging 完成到页面可绘制 | 原子提交和布局成本 |
| `user_visible_total_ms` | 点击到成功/错误/澄清状态可见 | 主要前台 SLA |
| `slow_notice_ms` / `cancel_ack_ms` | 点击到慢提示、取消到界面确认 | 长尾体验是否可控 |

另记录输入/输出 token、模板/缓存命中、Provider 尝试次数、队列长度、在途数、连接数、event-loop lag、线程数、RSS、CPU、文件描述符、SQLite 锁等待/数据库连接池占用和 Qt GUI heartbeat 延迟。

#### 测试场景

- 冷启动与预热后的 template、cache、正常 LLM、越界前置拒绝、Provider 错误五条路径分开报告；不能把快拒绝与慢成功平均在一起。
- 并发级别至少覆盖 1、业务目标 `C_target`、两倍短时突发和持续慢 Provider；实际数字由公司峰值、Provider 配额和部署方式确定并写入报告。
- 对 429、熔断、排队满、取消和后台完成分别测量用户可见时间，而不只测 HTTP 总时间。
- 负载阶段验证吞吐和有界资源；soak 阶段验证连接泄漏、缓存增长、QObject/reply 泄漏、SQLite/WAL 或中心数据库稳定性。
- Qt 前台在生成、批量组件刷新和 Surface 提交期间持续采样 GUI heartbeat；Provider 异步不代表组件 factory 或 Renderer 一定不会卡 UI。

时延报告至少给出 count、min、p50、p90、p95、p99 和 max；样本不足以稳定估算高分位时必须明确标注，不用单个 max 冒充 p99。成功、受控拒绝、超时和各降级路径分别统计。

### 组件视觉、几何与兼容评测

视觉评测以可执行几何不变量为主，截图评审为辅：

- 目标窗口尺寸和 100%/125%/150% 等受控缩放下，交互控件不得被不可达裁剪或重叠；超过 viewport 时滚动必须能到达所有叶；
- weight、Row/Column、align/justify 通过几何关系和容差断言，不要求像素完全一致；
- 表格、树、Tab、长文本、空数据、错误状态和 loading 状态分别取样；
- native/图形组件验证 context 恢复、隐藏/显示、跨布局重排和销毁，不只看静态截图；
- Qt 5.12.8、GCC 7.3/9.3 继续作为受控矩阵；真实部署新增操作系统/显卡/第三方二进制组合时，只加入实际支持矩阵。

截图基线只比较稳定区域；时间、随机 ID、动态数据先使用固定 fake。不能为了截图一致而关闭真实组件必须验证的异步和状态行为。

### 真实 Provider 的概率评测

生产 temperature 为 0 也不代表输出绝对确定。真实 Provider 评测采用以下规则：

- 关键 smoke 每次候选发布都执行；主语料按能力、边界、语言、组件域和起始 Surface 分层抽样，不能只挑历史成功项。
- 关键样本重复多次，报告每次尝试，不允许失败后重试并只保存成功结果。重复次数由费用预算和期望置信度确定，写入运行元数据。
- Provider/model/system Prompt/PlanningOutcome Schema/Catalog 候选算法任一改变都建立新 run，不与旧模型结果混合。
- 比例指标报告分子、分母和置信区间；延迟按成功/错误路径分别给分布。样本过少时只报告观察值，不包装成稳定概率。
- 真实调用前先通过全部离线门禁，并明确请求数、费用、密钥轮换和报告脱敏；中断运行保存 `incomplete`，不得当作完整基线。

Provider 评测的核心指标至少包括：端到端意图满足率、正确受控拒绝率、非法 PlanningOutcome 率、非法 LayoutPlan 率、语义 no-op 率、组件选择准确率、稳定 ID 正确率、首次失败阶段和各阶段时延。

### 变形、边界和属性测试

除人工样本外，使用变形关系扩大覆盖而不手写大量同义句：

- 同义改写、标点和无关礼貌语不应改变业务结果；
- “左/右”“上/下”反转后，结构应按关系反转而不是保持原样；
- 在支持请求中加入一个关闭能力子句，结果必须从 surface 变为整体拒绝；
- 缩减权限或 Effective Catalog 不得扩大候选集或命中旧权限缓存；
- 添加无关 Catalog 组件不应改变明确点名请求；
- 相同 Prompt 和相同 Surface 的重复编译保持业务 ID，新增实例 ID 确定且无冲突；
- 节点数、深度、weight、文档大小在上下边界形成合法/非法成对 Fixture；
- Python Validator 接受/拒绝集合与 Qt Validator 对共享 Fixture 保持等价。

属性生成器只生成可解释、可缩减的用例；发现失败后保存最小 seed 和缩减结果到回归集。随机测试没有保存 seed、版本和 oracle 时不能作为审计证据。

### 数据划分、版本与治理

- **critical smoke**：少量最高价值、每次都运行的稳定用例，包含现有七场景但不局限于七条。
- **regression**：所有已确认缺陷的最小复现，追加式维护；修复后不删除，行为改变时提升 corpus version。
- **development**：开发者可见，用于调试 Prompt、规则和算法。
- **holdout**：由质量负责人维护的未参与日常调参样本，在候选发布时运行，防止只针对公开措辞优化。
- **fault/load**：不与自然语言正确率混算，分别报告可靠性和容量。

稳定样本 ID 永不复用；Prompt、Fixture、oracle 或业务含义改变时创建新样本或提升语料版本。旧结果保留源码 commit、corpus/Schema/Catalog/策略版本、Provider/model、temperature、timeout、并发、硬件/部署、seed、开始结束时间、完成状态和 `apiKeyRecorded=false`。

真实业务 Prompt 进入数据集前必须去除姓名、账号、订单号、URL、token 和其他敏感内容；权限与租户使用合成 Fixture。报告默认不保存完整 Provider 原始响应，诊断所需样本经脱敏后单独受控保存。

### 指标口径与发布门禁

指标不得相互替代：

- `contract_valid_rate`：输出合同合法率；不代表意图满足。
- `intent_satisfaction_rate`：满足全部 oracle 的比例。
- `controlled_rejection_rate`：应拒绝样本被正确拒绝的比例；不与支持请求成功率相加包装总通过率。
- `semantic_noop_rate`：请求要求变化却返回等价 Surface 的比例；真实幂等请求单独统计。
- `fallback_success_rate`：进入异常路径后，得到精确缓存/模板/备用结果或正确可操作错误的比例，并按降级类型拆分。
- `state_preservation_rate`：要求保留的业务状态在重排/失败后仍存在的比例。
- `selection_top_k_recall` 与 `final_selection_accuracy`：分别衡量候选召回和 LLM 最终选择。
- `user_visible_total_ms`、错误率、吞吐和资源峰值：按路径、并发级别和部署环境拆分。

硬安全门禁采用零容忍：关闭能力被提交、无权限组件进入候选/Surface、非法 DSL 进入 Renderer、错误/晚到结果覆盖活动页面、跨租户缓存命中、业务写操作被错误重放、密钥进入报告，任一发生即阻断发布。

确定性单元/集成/Qt 合同用例必须全部通过。Provider 意图率、p95/p99、目标并发、误拒绝率、取消确认时间和组件直接注册比例属于业务 SLO：先用 v2 基线得到现实分布，再由产品、架构和运维共同确定阈值；文档不凭空承诺数字。后续版本既要达到绝对门禁，也不得相对最近批准基线出现超过容忍度的回归。

### 运行节奏与报告结构

| 时机 | 执行内容 | 是否调用真实 Provider |
|---|---|---|
| 每个 PR | L0–L3、critical smoke 的 fake 版本、边界/异常回归、受影响 Qt 测试 | 否 |
| 夜间/定期 | 属性与变形测试、短负载、资源泄漏扫描、全量确定性语料 | 默认否 |
| 真实组件变更 | 该组件认证矩阵、核心代表组件、视觉/缩放和生命周期 | 否，除非 Catalog 描述也变化 |
| Provider/Prompt/Catalog/策略变更 | 离线全门禁后运行真实 Provider 分层样本与重复采样 | 是，明确确认次数和费用 |
| 候选发布 | holdout、真实 Provider、目标并发、故障恢复、短 soak、工具链矩阵 | 是 |
| 生产灰度 | 合成探针、聚合 SLO、错误阶段、取消/重试和熔断恢复 | 仅经审批的正常产品流量 |

一份评测报告先给出运行是否完整和环境元数据，再分别列出功能正确性、边界安全、异常兜底、Provider 稳定性、前台时延、并发容量、组件认证和已知缺口。报告必须保留失败样本和分母，不能只输出一个总分；历史报告不可被新运行静默覆盖。

### 评测建设的实施顺序

1. 先升级 runner 的报告模型和 oracle，给现有 50 条补齐结构、增删、稳定 ID、错误阶段和页面状态断言；七场景标为 critical smoke。
2. 实现 fake Provider 故障矩阵和统一错误合同断言，覆盖异常章节的每种 stage/reason；同时把 `PB-048` 新行为加入 v2 regression。
3. 增加状态序列 runner，将 Qt Renderer、CompositionClient、缓存/模板和 late reply 串成端到端测试。
4. 接入第一批真实 QWidget 时建立组件认证矩阵、几何探针和适配成本记录。
5. 候选召回启用前增加组件混淆与权限集；启用后报告召回和最终选择两个阶段。
6. 异步 Provider、限流和缓存完成后增加目标并发、突发、熔断恢复和 soak；最后运行真实 Provider v2 基线。

这个顺序优先验证已知风险和新代码路径，不要求第一天就制作庞大语料。每次新增样本都应对应一个业务需求、真实失败、边界类别或组合覆盖缺口；没有明确 oracle 的 Prompt 不进入发布门禁。

## 分阶段落地顺序

以下阶段保留各主题之间的技术依赖说明。实施时不得把阶段 A 的异常、长尾、并发与评测一次性合并；当前拆分后的权威顺序为“能力越界→统一异常合同→最小并发治理→评测闭环→LLM 长尾→真实组件”，详见[扩展 Change 创建与实施路线图](change-implementation-roadmap.md)。

### 阶段 A：先建立统一异常边界并修复长尾

- 建立能力策略、Intent Guard、PlanningOutcome 和统一错误合同，把 `PB-048` 固定为明确拒绝回归。
- 将 Provider 客户端改为生命周期内复用的异步 HTTP 客户端。
- 移除共享请求可变状态，加入 requestId、阶段计时、有界并发、短队列截止和稳定过载错误码。
- 细分连接超时、读取超时、429、5xx 和无效响应；实现精确缓存/模板优先、单次受控重试、自适应并发与短时熔断。
- Qt 增加软等待提示、主动取消和 generation 防过期提交；继续完整 Surface 原子提交。
- 为 CalculationService 的相同读请求增加 in-flight 合并，避免同类组件轮询放大。
- 用现有 50 样本、边界语料、损坏 Fixture、测试 QWidget 和并发故障注入重新建立延迟、正确率和资源基线。

完成条件：异常停在正确阶段；关闭能力、非法 DSL、过期响应和失败 staging 均不能产生提交；慢 Provider 不耗尽无界线程/连接；并发请求不串线；现有合同测试与意图验收不回归。

### 阶段 B：真实组件小批认证

- 选择覆盖普通表单、Model/View、Service、定时器、内部容器和 native 风险的代表组件。
- 默认直接 Registry 工厂，按失败证据增加薄 Adapter。
- 增加 CMake/Registry/Catalog 一致性检查和每组件生命周期测试。
- 灰度开放 Effective Catalog，记录直接、Adapter、暂不支持的原因。

完成条件：代表组件在创建、重排、状态保留、失败回退和销毁路径上可重复通过；没有为未出现的问题扩展协议。

### 阶段 C：按混淆证据扩展选择机制

- 先补 Catalog 的业务域、别名和混淆用例。
- 当全量 Catalog 影响 token 或正确率时增加本地候选召回。
- 为高频业务布局增加少量批准模板，为显式意图增加确定性后验断言。
- 只有指标仍不满足时，评估独立分类器或 embedding。

完成条件：重点业务意图的候选召回和最终选择达到业务方确认的门禁，越权组件召回为零，no-op 有明确诊断。

### 阶段 D：仅在集中部署指标触发后扩容

- 按公司统一平台接入鉴权、租户上下文、中心关系数据库和可观测性。
- 根据 Provider 全局配额选择网关限流或共享令牌；根据跨实例缓存/任务事实决定是否引入 Redis 或队列。
- 以真实峰值 `C_target` 和两倍短时突发压测，不用单机线程数推算生产容量。

完成条件：实例扩缩容不破坏权限、缓存隔离、幂等和 Provider 配额；数据库和 Provider 均有明确过载行为。

## 暂不纳入的设计

为保持 MVP 边界，现阶段明确不做：

- 不让 LLM 生成 Qt 代码、QSS、业务 Action 或网络请求。
- 不为了等待动画而做未校验 LayoutPlan 的增量 QWidget 渲染。
- 不建立强制所有真实组件继承的通用 Adapter 框架。
- 不把裸按钮、Label、输入框等细粒度 Qt 控件全部开放给模型；优先暴露完整业务面板。
- 不在没有准确率证据时增加第二次 LLM 意图分类调用、向量数据库或复杂 Agent 路由。
- 不在本地单用户模式中预装 Redis、消息队列和中心数据库。
- 不把 Grid、Dock、Splitter、响应式、样式或 Action 混入本轮扩展；这些能力应分别由真实业务需求和独立 change 证明必要性。

以上顺序使每一层新增实体都对应一个已确认问题：异步客户端解决阻塞 I/O，闸门解决无界在途，薄 Adapter 解决具体 QWidget 不兼容，候选召回解决 Catalog 混淆；没有指标触发时，不继续增加中间件和协议层。
