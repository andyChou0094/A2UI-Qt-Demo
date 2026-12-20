# A2UI-Qt 面试答辩与证据口径

更新日期：2026-12-18

本文包含当前项目证据和后续设计答辩口径。已经实施的能力、实际运行的测试见[开发状态](development-status.md)和[验证与评测报告](verification-and-evaluation.md)。最小并发治理、完整统一异常合同和 L0–L7 评测闭环部分属于后续设计讨论，尚无对应实现和实测结果。

## 先说清楚项目边界

当前模型一次返回封闭的 `decision/intentKind/capabilities/version/root`，Backend 先校验能力元数据，再将通过门控的 LayoutPlan 编译为 `SurfaceSpec`。Python 与 Qt 双重校验后由 Renderer 原子提交。并发、异常和评测治理的后续目标，是让这条链路在慢 Provider、错误输出、取消和多用户同时请求时仍然有界、可解释、不可越权。

本轮真实 Provider 140/140 完成，oracle 通过 138/140（98.57%）。25/25 关闭能力拒绝且下游零调用，83/83 成功候选通过 Qt 渲染，57/57 HTTP 422 保留页面。2 条明确布局因模型输出格式错误失败；完整启用门槛仍待复验。完整计数、环境、失败阶段和时延见[本轮评测证据](verification-and-evaluation.md#统一调用启用门槛)。

面试中所有“成功率”都要先说明成功的定义：

- `contract_valid_rate` 只表示输出通过 DSL/图结构校验；
- `intent_satisfaction_rate` 还要求满足 Prompt 的结构化 oracle；
- `controlled_rejection_rate` 表示越界请求被正确拒绝；
- `state_preservation_rate` 表示要求保留的 QWidget 状态在重排或失败后仍存在。

这几个指标不能相加包装成一个“产品通过率”。

## 0. QWidget 状态存储与旧组件复用

### 状态不是统一存在 Renderer 中

Renderer 不读取、序列化或复制业务组件内部状态。状态由原来的 QWidget 及其业务 Service 按所有权分别保存：

| 状态类型 | 实际保存位置 | 复用 QWidget 后是否保留 | 删除组件/重启后是否保留 |
|---|---|---|---|
| Calculator 当前输入和屏幕上的计算结果 | `Calculator` 内部 `QLineEdit::text()`，状态提示在 `QLabel` | 是，因为仍是同一个对象 | 否，除非业务层另行持久化 |
| NotePad 未提交草稿 | `NotePad` 内部 `QTextEdit` document | 是 | 否；它被定义为本地瞬时草稿 |
| History 当前选中行和未保存备注 | `QListWidget`、`QLineEdit` 及组件成员 | 是 | 未保存部分不保留 |
| 计算历史记录 | Backend `CalculationRepository` 的 SQLite；前端 `recordData_` 是显示缓存 | 是，并会继续刷新 | 是，业务数据可重新查询 |
| Clock 运行状态 | `Clock` 内部 `QTimer` 和 label | 是，定时器不重建 | 删除组件后停止 |

因此“状态复用”的本质是对象身份复用，而不是 Redux 一类集中状态仓库，也不是在重排前调用 `saveState()`、重排后再恢复。比如计算器算出 `42` 后，`42` 已经在原 `QLineEdit` 对象中；Renderer 只是把包含它的同一个 `Calculator*` 从旧布局移到新布局，所以文本、signal/slot、定时器和组件成员自然仍在。

需要区分“计算器当前显示结果”和“计算历史”：前者是 QWidget 的瞬时 UI 状态；成功计算产生的业务记录通过 `CalculationService` 写入 SQLite，History/Stats 再通过 Service 查询。即使 History QWidget 被真正删除后重新创建，持久化记录仍能取回，但它原来的选中行、滚动位置和未保存备注不会自动回来。

### `(id,type)` 为什么能识别同一个 QWidget

Renderer 维护两张活动表：

```text
activeLeaves[id] = QWidget*
activeTypes[id]  = componentType
```

Compiler 负责保证跨次编排中需要保留的业务叶继续使用稳定 ID。例如：

```text
旧 Surface: calculator-main / Calculator
新 Surface: calculator-main / Calculator
```

两者 `(id,type)` 相同，Renderer 才复用原指针。如果 ID 相同但 type 从 `Calculator` 变成 `NotePad`，则不能复用，因为对象类、状态语义和工厂合同不同；它会进入 replace。只有 type 相同但 ID 不同也不能复用，因为这可能表示两个独立 Calculator 实例。

### 一次完整复用链路

以“把原来的计算器从上方移动到左侧”为例：

1. **服务端生成目标。** Provider 只在 LayoutPlan 中引用 `existing(calculator-main, Calculator)`；Compiler 保留该业务 ID，生成新的完整 SurfaceSpec。
2. **Qt 先做完整校验。** SurfaceValidator 检查封闭字段、Catalog、ID 唯一性、引用可达、节点数和深度。失败时 Renderer 还没碰活动树。
3. **遍历目标叶并分类。** 对每个目标 `(id,type)`：
   - 活动表中存在相同 `(id,type)`：`reused`；
   - ID 存在但 type 不同：`replaced`；
   - ID 不存在：`created`；
   - 旧 ID 不在目标中：`removed`。
4. **在 staging owner 下建候选树。** 新 layout 容器和新业务 QWidget 都以临时 `stagingOwner` 为 parent。复用叶此时不能提前从旧页面拿走，因此在目标位置先放一个 placeholder。
5. **候选构建失败就回滚。** 工厂返回 null、parent 合同错误或子树构建失败时，直接删除 `stagingOwner`，Qt 的 parent-child 机制会清理所有新容器、新组件和 placeholder；活动树与旧 QWidget 没动。
6. **进入短提交区。** 完整候选已经成功后，保存当前焦点；从旧 layout `removeWidget(oldLeaf)`，把原 `QWidget*` 临时 reparent 到 host，再用 `replaceWidget(placeholder, oldLeaf)` 放入目标布局。这里移动的是指针，不是复制状态。
7. **切换活动根。** 把 staged root 挂到 host，移除并删除旧容器树；复用叶已从旧 parent 脱离，因此不会跟随旧容器析构。真正 removed/replaced 的旧叶则由旧树析构清理。
8. **更新活动表并恢复焦点。** `activeLeaves/activeTypes/activeSurface` 一次换成目标快照；仍存在的焦点对象重新获得焦点。

这里的“原子”是 GUI 线程上的逻辑原子提交，不是数据库事务或 CPU 原子指令：耗时且可能失败的校验、工厂创建和目标树构建都在 staging 阶段完成，真正修改活动树的提交区很短；Qt GUI 事件循环不会在这段同步代码中并发执行另一次 Renderer 提交。

### 具体例子：从上下布局改成左右 2:1

假设当前页面已经是“计算器在上、历史记录在下”。当前可渲染的 `SurfaceSpec` 是：

```json
{
  "version": "0.1",
  "surfaceId": "main",
  "root": "layout-1",
  "nodes": [
    {
      "id": "layout-1",
      "type": "Column",
      "children": ["calculator-main", "history-main"],
      "gap": "medium"
    },
    {"id": "calculator-main", "type": "Calculator"},
    {"id": "history-main", "type": "CalculationHistory"}
  ]
}
```

用户在 `calculator-main` 中输入并计算 `1+2`，当前 `QLineEdit` 显示 `3`。注意 `3` 不在 SurfaceSpec 里：SurfaceSpec 只描述组件身份和布局，不携带组件内部状态。

然后用户说：“计算器放左边，历史记录放右边，宽度 2:1。”模型只允许输出 `LayoutPlan`：

```json
{
  "version": "0.1",
  "root": {
    "kind": "layout",
    "type": "Row",
    "gap": "large",
    "justify": "start",
    "children": [
      {
        "kind": "existing",
        "id": "calculator-main",
        "type": "Calculator",
        "weight": 2
      },
      {
        "kind": "existing",
        "id": "history-main",
        "type": "CalculationHistory",
        "weight": 1
      }
    ]
  }
}
```

这份计划表达的是意图，不是渲染图：`kind=existing` 表示必须引用 current Surface 中真实存在且 type 匹配的业务叶；模型可以声明相对权重，但不能为新节点指定最终 ID，也不负责 `surfaceId`、平铺节点表和引用完整性。

Compiler 接收 `LayoutPlan + current Surface`，先验证两个 existing 引用确实满足：

```text
current[calculator-main] == Calculator
current[history-main]    == CalculationHistory
```

然后输出完整 `SurfaceSpec`：

```json
{
  "version": "0.1",
  "surfaceId": "main",
  "root": "layout-1",
  "nodes": [
    {
      "id": "layout-1",
      "type": "Row",
      "children": ["calculator-main", "history-main"],
      "gap": "large",
      "justify": "start"
    },
    {
      "id": "calculator-main",
      "type": "Calculator",
      "weight": 2
    },
    {
      "id": "history-main",
      "type": "CalculationHistory",
      "weight": 1
    }
  ]
}
```

字段变化可以逐项解释：

| LayoutPlan 字段/结构 | Compiler 后的变化 |
|---|---|
| 顶层只有 `version/root` | 增加 `surfaceId="main"`、根 ID 和完整 `nodes` |
| `root` 是嵌套对象 | `root` 变为字符串引用 `layout-1` |
| `kind="layout"` | `kind` 被消费，生成带确定性 ID 的 `Row` 节点 |
| `children` 是两个嵌套计划节点 | 变为有序 ID 引用数组 |
| `kind="existing"` | 校验 current Surface 后被消费，原业务 `id/type` 原样保留 |
| 子节点 `weight` | 复制到对应业务节点，供 Qt layout stretch 使用 |
| 组件内部的 `3`、选中行、草稿 | 从未进入 DSL，仍只存在原 QWidget 中 |

Renderer 对新旧目标做 reconciliation：

```text
旧容器：Column(layout-1)        → 重建为 Row 容器
calculator-main / Calculator   → (id,type) 相同，复用原 Calculator*
history-main / CalculationHistory → (id,type) 相同，复用原 History*
```

所以最终页面从上下变成左右 2:1，但计算器仍是之前那个对象，`QLineEdit` 中的 `3`、signal/slot 和成员变量都没有被重新初始化。

这里还有一个容易误解的点：前后容器 ID 都可能被确定性分配为 `layout-1`，但这不表示复用了旧容器 QWidget。Compiler 的稳定身份策略重点保护业务叶；Renderer 的 `activeLeaves_` 也只缓存业务叶。Row/Column 容器无业务状态，每次都按目标树重建。

如果模型把第一项写成：

```json
{"kind":"new","type":"Calculator","weight":2}
```

Compiler 会分配例如 `calculator-1`，Renderer 会创建新的 Calculator，因此输入框为空；它不会错误地继承 `calculator-main` 的 `3`。如果写成不存在的 existing ID 或 ID/type 不匹配，则 LayoutPlan Validator 直接拒绝，不会进入 Renderer。

### 状态复用的边界

- 只有同一次活动页面演进中仍存在的相同 `(id,type)` 才复用；组件被删除后过几次又用同一 ID 加回来，不保证找回原瞬时状态。
- 如果业务要求“删除再添加仍恢复草稿”，就必须给该组件设计独立持久化/Memento 合同，不能让 Renderer 反射读取任意 QWidget 内部字段。
- 复用对象不会撤销业务组件已经完成的外部副作用。例如计算记录写入 SQLite 后，即使本次布局后来失败，也不应由 Renderer 回滚这条业务记录；布局事务和业务事务是两个边界。
- native window、OpenGL、WebEngine 等特殊组件不能默认安全 reparent，必须先通过组件认证；不通过的组件应包装或禁止参与动态重排。

## 1. 并发与一致性治理

### 一句话回答

我把编排拆成“异步 I/O + 有界准入 + 请求级 deadline + 客户端 generation”四件事：Provider 调用不占用一个长期阻塞线程；Semaphore 控制真正的在途请求数；全局和单用户限流控制请求速率；每个请求带绝对截止时间，所有重试、排队、备用路径共用这一个预算；Qt 端只接受当前 generation 且基于同一份 base Surface 的结果，因此取消、重复点击和乱序响应都不会覆盖新页面。

后端错误统一返回 `stage`、稳定 `code`、细分 `reason`、`retryable`、`requestId`，必要时附有受上限约束的 `retryAfter`；用户界面只展示可行动的摘要，诊断日志才记录阶段耗时和内部错误详情。

### 把这句话翻译成一次真实请求

假设用户点击了“把计算器放左边，历史记录放右边”：

```text
Qt 点击
  │ 生成 requestId=R100，generation=7，记录 baseSurfaceHash=S1，deadline=现在+100s
  ▼
Backend 校验输入和权限
  │ 先查批准模板/精确缓存；未命中才继续
  ▼
单用户限流 → 全局限流 → 等待 provider Semaphore
  ▼
共享 httpx.AsyncClient 复用一个到 Provider 的连接
  ▼
Provider 返回 LayoutPlan
  ▼
Compiler + Python Validator 生成并校验 SurfaceSpec
  ▼
Qt 收到结果，确认 generation=7、baseSurfaceHash=S1 仍匹配
  ▼
GUI 线程 staging，Qt Validator 通过后原子提交
```

这几个名词各自只负责一件事：

- **共享异步连接池**管“连接怎么复用”。例如 20 个请求不必新建 20 个 TCP/TLS 连接，而是由同一个 `AsyncClient` 复用有限连接；它不负责决定允许多少请求。
- **有界 Semaphore**管“同时有多少个请求正在占用 Provider 名额”。例如 `C=8` 时最多 8 个请求进入 Provider，其余在短队列等待；等不到名额就返回 `provider_busy`，不无限堆积。
- **全局限流**管“整个服务每秒发多少请求/token”；**单用户限流**管“一个用户每秒能发多少请求、同时占多少名额”。它们防止的是请求进入过快，不是连接泄漏。
- **request deadline**管“这一整次请求最晚什么时候结束”。排队、连接、Provider、重试、解析和传输都从同一个绝对截止时间扣预算；不是每个阶段都重新给 90 秒。
- **requestId**管“这一次逻辑请求是谁”。客户端重试时可以带回同一个 `requestId`，后端就能查询正在执行的任务或短期结果，避免重复调用。若要合并两个内容完全相同但客户端生成了不同 ID 的请求，还需要用规范化请求内容生成 `dedupKey`；严格说，不能只靠 requestId 自动判断“相同”。
- **Qt generation**管“这个结果现在还是否有资格更新页面”。用户先发 A（generation=7），随后取消并发 B（generation=8）；A 晚到时即使 HTTP 成功，也因为 generation=7 不是当前值而被丢弃。

一个简化的后端伪代码如下：

```python
async def compose(req):
    request_id = req.request_id or new_id()
    dedup_key = canonical_key(req)
    if flight := in_flight.get(dedup_key):
        return await flight.result()             # 合并相同在途请求

    if template := match_approved_template(req):
        return compile_and_validate(template, req) # 不调用 Provider
    if cached := exact_cache.get(dedup_key):
        return compile_and_validate(cached.plan, req)  # 命中仍要复核

    deadline = monotonic() + TOTAL_BUDGET
    await user_limiter.acquire(req.user, deadline)
    await global_limiter.acquire(deadline)
    async with acquire_with_deadline(provider_slots, deadline):
        result = await call_provider_with_shared_client(req, deadline)
    return compile_and_validate(result.plan, req)
```

真实实现还会在 `finally` 中释放 Semaphore、记录阶段耗时，并在客户端再次检查 generation/base revision；伪代码只是说明职责，不代表可以跳过错误处理。

### 线程、连接池和 CPU 工作怎么分

先明确技术栈：JUC 是 Java 的 `java.util.concurrent`，本项目没有使用 JUC。Backend 是 Python/FastAPI，Provider HTTP 使用应用生命周期内共享的 `httpx.AsyncClient`（底层 HTTPX/httpcore 连接池）；Qt 客户端使用长期存在的 `QNetworkAccessManager`，它也会复用符合条件的 HTTP 连接。

1. **FastAPI 主链路使用 async。** 应用启动时在 lifespan 创建一个共享的 `httpx.AsyncClient`，配置连接池、连接/写入/读取超时和最大连接数；请求结束不销毁客户端，应用关闭时统一关闭。这样慢 Provider 只挂起协程，不把 FastAPI 的工作线程长期占满。
2. **Provider 在途上限由 Semaphore 控制。** `provider_slots` 是进程内 `asyncio.Semaphore(C)`。只有真正准备向 Provider 发起调用时才 `acquire()`，拿到名额后才计入在途；在等待闸门时超出 `queue_deadline` 直接返回 `provider_busy`，不会把请求无限堆在内存里。`C` 是配置项，按账户配额、连接池上限和 L6 压测调整，不写死在业务代码中。
3. **CPU 型小任务另设小型线程池。** JSON Schema、图遍历和哈希通常很快；如果真实组件认证后出现明显 CPU 峰值，才把这些纯函数放进一个有界 `ThreadPoolExecutor`（例如 `max_workers=2`），禁止把 Provider I/O 重新放回线程池。Qt QWidget 创建、parent/reparent 和提交始终在 GUI 线程。
4. **Qt 前端只有一个 GUI 线程。** `CompositionClient` 通过 `QNetworkAccessManager` 异步收发，不在 GUI 线程同步等待；Renderer 在 GUI 线程先构建 staging 树，完整通过校验后一次替换活动根布局。

Semaphore 的释放放在 `try/finally`，包括超时、取消、解析失败和 Provider 抛异常的路径；统计上同时记录 `queued`、`in_flight` 和 `completed`，避免只看 HTTP 状态而漏掉“槽位泄漏”。单进程时这些闸门是进程内强约束；多进程/多实例部署后，全局 RPS、租户配额和相同请求合并必须上移到网关或共享限流/任务层，进程内 Semaphore 仍只负责保护本实例的连接和内存。

### 连接池参数如何设置

一个单进程起步配置可以是：Provider Semaphore `C=8`，`max_connections=12`，`max_keepalive_connections=8`，`keepalive_expiry=30s`，`connect=3s`，`write=5s`，`read=90s`，`pool=2s`；Backend 总 deadline 100 秒，Qt 客户端 120 秒。这里的数字是可压测调整的基线，不是所有环境的固定答案。

- `max_connections` 略大于 Provider Semaphore，是为了给健康探针或短控制请求留余量；不能小于实际可能并行的外部调用数，否则会在 HTTPX 池内形成第二个不可见长队列。
- `max_keepalive_connections` 接近稳定并发数，避免反复 TCP/TLS 握手，又不长期保留大量空闲连接。
- `connect` 应较短，用于快速识别地址/TLS/网络故障；`read` 覆盖模型真实长尾；`pool` 应与队列 deadline 一样短，防止已经通过 Semaphore 的请求又长时间等待连接。
- 并发 `C` 由 `min(Provider 在途配额, 连接上限, 实例资源上限, 压测得到的安全并发)` 决定。也可以先用 Little's Law 粗估 `C≈目标到达率×平均服务时间`，再用 L6 的 p95/p99、429、RSS、event-loop lag 和取消恢复情况校准。

配置关系必须满足：

```text
Qt timeout > Backend total deadline > Provider read budget + 本地处理余量
Provider Semaphore <= 可用于 Provider 的连接数
队列等待 + 下一次安全尝试预算 <= 剩余 deadline
```

### Semaphore、全局/单用户限流分别解决什么

它们不是同一个阀门：

| 机制 | 限制对象 | 解决的问题 | 超限行为 |
|---|---|---|---|
| `Semaphore(C)` | 同时执行 Provider 调用的数量 | 防止慢请求耗尽连接、内存和 Provider 在途配额 | 等待超过 queue deadline 返回 `provider_busy` |
| 全局 token bucket | 整个服务单位时间可发出的请求/token 预算 | 防止多用户合计打爆账户 RPS 或 token 配额 | 返回 `429/Retry-After`，不进入无限排队 |
| 单用户 bucket + in-flight 上限 | 某个用户/租户的速率和同时请求数 | 防止一个用户占满所有槽位，也避免重复点击 | 返回 `user_rate_limited` 或合并到同一 `requestId` |

入口顺序是“请求大小与权限校验 → 精确模板/缓存短路 → 单用户限流 → 全局限流 → Semaphore 排队 → Provider”。模板和精确缓存命中不消耗 Provider 槽位，但仍走当前版本的 Compiler/Validator。

演进完成后的基线配置会写入运行报告，而不是藏在代码里。例如一个单进程部署可从 `C=8`、每用户最多 2 个在途、全局 token bucket 受账户配额约束、队列等待 2 秒起步，再用 L6 结果调参。面试中应强调“8 和 2 秒是可配置基线，不是普适常数”。

具体实现使用两层 token bucket 加一层 in-flight counter：

```text
userBucket[userId].tryConsume(1)      # 控制单用户速率
userInFlight[userId] < 2              # 控制单用户同时占用数
globalBucket.tryConsume(estimatedCost)# 控制账户总 RPS/token 预算
providerSemaphore.acquire(timeout=queueBudget)
```

token bucket 按单调时钟补充令牌，桶容量允许小突发，补充速率对应允许的持续速率。`userId/tenantId` 必须来自认证上下文，不能相信 Prompt 或随意使用可伪造 header；只有无法认证的本地 Demo 才退化到进程会话身份。请求结束在 `finally` 中减少 `userInFlight`；速率令牌通常不退还，因为请求已经消耗了准入机会。超限返回稳定错误码和受上限约束的 `Retry-After`。

单进程时可用内存 map、`asyncio.Lock` 和定期清理空闲 bucket；多 worker/多实例时，如果仍各自限流会把全局额度放大为“每实例一份”，因此必须把全局/租户 token bucket 放到 API Gateway 或用 Redis Lua 原子扣减。每实例 Semaphore 仍保留，用来保护本实例的连接池和内存。

### request deadline 如何贯穿整条链路

请求创建时生成 `requestId`，并计算绝对 `deadline_at`。所有阶段只消费剩余预算：

```text
deadline_at
  = 接收时间 + 总预算
  ├─ 排队等待
  ├─ Provider connect/write/read
  ├─ 有限重试与 Retry-After 等待
  ├─ 统一响应元数据、LayoutPlan 解析、Compiler、服务端校验
  ├─ Backend→Qt 传输
  └─ Qt 校验、staging 和提交
```

实现上，HTTPX 的 connect/read/write/池超时不能超过剩余 deadline；重试前先判断“退避 + 下一次调用的最小预算”是否仍在截止时间内。Qt 的总预算大于 Backend，Backend 大于 Provider，例如 Provider 90 秒、Backend 100 秒、Qt 120 秒只是一个配置关系示例，具体值随部署和压测记录在报告中。到了硬截止时间，不再启动新重试或备用调用，返回 `composition_deadline_exceeded`，活动页面不变。

软等待阈值只影响体验：例如 8 秒显示“仍在生成，可取消”，不等于失败。用户取消后，客户端立即停止等待并递增 generation；Provider 不支持取消时，后端完成的结果最多进入短期缓存，不能直接推送并应用。

### requestId、去重和 generation 如何保证一致性

- **合并相同在途请求：** 去重键包含用户/租户、规范化 Prompt、base Surface 哈希、Catalog/策略版本和权限范围。相同键只保留一个 Provider 调用，其他请求订阅其结果。
- **防止晚到覆盖：** Qt 为每次发起/取消/重试递增 `generation`。回复必须同时满足 generation、`requestId`、base Surface revision、Catalog/策略版本仍匹配，才进入 Renderer；否则只记录 `stale_result`。
- **原子提交：** Renderer 在 staging 区创建/复用 QWidget、挂接布局并完成 Qt Validator；提交前再次比较活动 revision。失败或 revision 变化就销毁候选树，保留旧根和旧状态。
- **状态复用：** 叶节点按 `(id,type)` 匹配，容器可以重建，业务 QWidget 不因普通重排而重建。新实例 ID 由 Compiler 分配，模型不能伪造。

后端的合并表可以理解为：

```text
requestId -> 本次逻辑请求状态             # 同一个客户端重试/查询
dedupKey  -> SharedFuture + waiterCount   # 不同 requestId 的等价在途请求
```

第一个请求成为 leader 并创建 SharedFuture，随后相同 `dedupKey` 的请求只增加 waiter、等待同一个结果，不再次扣 Provider 配额。某一个 follower 取消，只移除自己的等待，不取消 leader；只有所有等待者都取消且 Provider 支持安全取消时，才尝试终止下游。Future 完成后从 in-flight 表删除，成功结果才可进入短 TTL 精确缓存；异常不会伪装成成功缓存。多实例时该表不能只放各进程内存，需要共享任务层，否则只能保证单实例合并。

#### `dedupKey` 实际长什么样

`dedupKey` 不是随机 UUID，而是“所有会影响规划结果的输入”的确定性哈希。先构造不含密钥的 key material：

```json
{
  "keyVersion": "compose-dedup-v1",
  "scope": {
    "tenantId": "tenant-a",
    "principalHash": "sha256:...U7",
    "permissionHash": "sha256:...P3"
  },
  "input": {
    "promptNormalized": "把计算器放左边历史记录放右边",
    "locale": "zh-CN",
    "baseSurfaceHash": "sha256:...S1"
  },
  "contracts": {
    "effectiveCatalogHash": "sha256:...C9",
    "policyVersion": "0.1",
    "layoutPlanSchemaVersion": "0.1"
  },
  "planner": {
    "provider": "primary-provider",
    "model": "configured-model",
    "promptTemplateVersion": "planner-v5",
    "temperature": 0
  }
}
```

对它做 canonical JSON（对象键排序、固定 UTF-8 和无多余空白；数组顺序保留，因为 children 顺序有语义），再计算：

```python
material = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
dedup_key = "compose:v1:" + hashlib.sha256(material.encode("utf-8")).hexdigest()
```

最终只会看到类似：

```text
compose:v1:64a0f8d0c527...9e31
```

各字段的作用是：

- `promptNormalized`：只消除 Unicode、首尾/连续空白和约定标点差异，不做危险的同义词模糊归并；
- `baseSurfaceHash`：同一句话作用于不同当前页面不能合并；Surface canonicalization 保留 `nodes/children` 有序语义；
- `effectiveCatalogHash/policyVersion/permissionHash`：可见组件或能力边界不同不能合并；
- `tenantId/principalHash`：默认不跨租户、跨用户共享含自然语言和页面上下文的在途结果；只有证明结果与用户无关后才可放宽到租户级；
- `provider/model/promptTemplateVersion/temperature`：规划配置不同可能产生不同结果，不能误合并主模型、备用模型或新旧 Prompt 版本。

以下字段故意不进入 `dedupKey`：

- `requestId`：不同 requestId 正是需要被合并的对象；把它加入就永远无法合并；
- Qt `generation`：它决定某个等待者能否提交结果，不影响 Provider 应生成什么；
- `deadline`：每个等待者保留自己的截止时间；短 deadline 的 follower 超时退出，不应取消仍有其他等待者的共享调用；
- trace/span ID：只用于观测，不影响业务结果。

例如两个请求只有 `requestId` 不同，其他 key material 完全相同，会算出同一个 `dedupKey` 并等待同一个 SharedFuture；如果用户在两次请求之间改变了页面，`baseSurfaceHash` 从 `S1` 变成 `S2`，即使 Prompt 完全相同也必须得到不同 key。

Qt 端的核心逻辑可以概括为：

```cpp
const quint64 myGeneration = ++generation_;
QNetworkReply *reply = postCompose(...);
reply->setProperty("generation", QVariant::fromValue(myGeneration));

// 用户取消或发起更新请求
++generation_;
reply->abort();

// reply finished
if (reply->property("generation").toULongLong() != generation_)
    return; // cancelled / out-of-order / late reply
if (replyBaseRevision != currentSurfaceRevision())
    return; // 页面在等待期间已经变化
renderer_->apply(validatedSurface);
```

`abort()` 只是尽快释放客户端资源，不能作为一致性保证，因为请求可能已经到达 Backend/Provider，甚至取消后仍返回成功。真正的保护是 generation 与 base revision 的提交前检查。

### 追问：为什么不用无限线程池、消息队列或双 Provider 竞速？

当前链路主要是一次 Provider I/O 加本地确定性编译，无需先引入 Celery/RabbitMQ。无限线程池会把上游长尾转化为本地资源耗尽；双 Provider 竞速会把费用和配额翻倍，还引入“哪个结果提交”的一致性问题。只有跨进程恢复、长连接无法维持或出现多个外部步骤时，才把同步接口升级为 `202 + jobId`，并沿用同一 base revision、deadline 和审阅后提交规则。

## 2. 失败阶段与分级降级

### 一句话回答

异常不是一个 `composition_failed`。我为每个阶段定义稳定的 `stage/code/reason/retryable`，先判断是否还能安全重试，再判断是否存在语义等价的模板、精确缓存或认证备用路径；没有可信结果就保留最后有效页面，绝不把“合法但遗漏用户要求”的 DSL 当成功。

### 失败阶段、处理方式和是否重试

| 阶段 | 典型问题 | 默认处置 | 自动重试/降级 |
|---|---|---|---|
| 请求输入 | 空/超长 Prompt、非法 current Surface | `invalid_request` / `invalid_current_surface`，提示修正 | 不重试；可由用户显式恢复默认 |
| 能力与意图 | 样式、脚本、Action、数据请求、Grid/Dock 等关闭能力；混合或含糊意图 | 统一 LLM 1 次，元数据门控返回 `unsupported_capability` / `unsupported_layout` / `intent_uncertain` | Parser、Compiler、Renderer 零调用，给出可改写示例 |
| 准入与排队 | 全局/单用户配额、Semaphore 满、队列截止 | `provider_busy` / `429`，附 `Retry-After` | 客户端按时间主动重试；模板/缓存仍可走 |
| Provider 配置 | Key、模型、TLS、代理配置错误 | `provider_unavailable`，告警 | 不反复重试；可切认证备用路径 |
| Provider 网络/运行 | connect/read timeout、429、5xx、拒绝连接 | 细分 `provider_connect_timeout`、`provider_rate_limited` 等 | 仅尚未收到响应字节的瞬态失败或合法 Retry-After 在剩余 deadline 内重试一次 |
| Provider 输出 | 空响应、截断 JSON、统一响应字段越界 | `intent_uncertain` | 保留脱敏样本入回归 |
| LayoutPlan | 未知 type、伪造 existing ID、重复引用、深度/节点/weight 越界 | `invalid_layout_plan` / `unsupported_layout` | 不自动修 DSL，不进入 Compiler |
| Compiler/服务端 Validator | ID 冲突、不可达节点、内部合同不一致 | `composition_internal_error` | 视为代码缺陷，告警隔离；不让模型“修复” |
| 意图后验 | 合法 DSL 但漏掉要求、选择错组件、语义 no-op | `intent_not_satisfied` | 不提交；澄清或走批准模板 |
| Backend→Qt 传输 | 断开、响应过大、乱序、晚到 | `transport_error` / `stale_result` | 由 requestId/generation 决定是否重试；旧结果不能覆盖 |
| Qt Validator/工厂/staging | 未注册 type、工厂 null、parent 错误、构建失败 | `invalid_surface` / `component_unavailable` | 不重试；销毁候选树，活动树不变 |
| 业务 Service | 已显示组件内部 API 超时、解析失败、保存失败 | 组件自己的业务错误 | 按业务幂等规则重试；保留组件最后有效数据，通常不回滚整页 |
| 取消/关闭 | 用户取消、窗口销毁、服务关闭 | `cancelled` | 不自动应用；下游晚到结果只入短缓存或标为过期 |
| 缓存/模板/策略 | 版本/权限错配、损坏、热更新竞态 | 丢弃候选并记录原因 | 可继续主路径，但必须使用本次快照 |

### 四种降级手段怎么做

1. **批准模板：** 对“恢复默认”“明确交换两个已存在组件”“业务确认的固定工作台”等低歧义命令，维护版本化的 `LayoutPlan`/Surface 模板。命中条件是确定性解析完整匹配；模板仍经过当前 Compiler、Python Validator、Qt Validator 和意图后验。模板不是模糊规则引擎，无法完整匹配就停止。
2. **精确缓存：** 缓存的是已经成功校验的规划结果，不缓存超时、429、5xx。键至少包含规范化 Prompt、base Surface 规范化哈希、Catalog 与能力策略版本、Effective Catalog 哈希、权限/租户和模板版本。命中后仍用当前版本重新校验；任意上下文变化都不能命中“相似答案”。
3. **熔断：** 按 Provider/账户维度统计连接失败、超时、5xx 和 429。连续失败达到阈值后短期开路，新请求不再等待到硬超时，只尝试模板/精确缓存并快速返回可解释错误；半开状态用少量探针恢复，成功逐步恢复并发，失败重新开路。熔断只隔离 Provider，不影响当前页面、本地业务和 DSL 导入。
4. **已认证备用路径：** 备用模型或 Provider 必须提前通过相同的统一响应 Schema、能力门禁、隐私/数据驻留和固定语料评测；运行时只在主路径属于可切换的配置/网络/5xx 类故障时启用，并共享总 deadline、费用预算和租户权限。主账户总配额耗尽时，不能假设“换一个模型”就有用；没有合规或等价保证就快速失败。

降级顺序是“精确缓存/批准模板 → 安全重试 → 已认证备用路径 → 后台完成（用户明确接受）→ 明确失败”。后台结果到达时，如果 current Surface 不再等于 base Surface，只提示 `stale_result`，由用户审阅，不能静默提交。

### 模板命中和缓存命中不是一回事

这两个概念经常被混在一起，但来源不同：

| 项目 | 批准模板 | 精确缓存 |
|---|---|---|
| 内容来源 | 代码/配置中预先审核的固定 `LayoutPlan` | 过去一次真实请求成功生成并通过校验的结果 |
| 是否依赖 Provider | 不依赖 | 首次不依赖，未命中时依赖 |
| 命中方式 | 对 Prompt 做确定性、封闭语法匹配 | 对完整上下文计算 `dedupKey` 后查表 |
| 典型例子 | “恢复默认工作台”“交换计算器和历史记录” | 同一个用户在相同页面、权限和版本下重复发同一句话 |
| 风险 | 模板过多会变成难维护的规则引擎 | 上下文变化时误用旧答案 |

模板匹配不是关键词包含。例如“恢复默认”只有在没有附加“再加一个统计面板”等冲突子句、当前 Surface 类型符合模板前置条件时才命中；否则走正常意图路径。模板输出仍需 Compiler、Python Validator 和 Qt Validator。

### 模板匹配的具体算法

模板匹配器不是再调用一个 LLM，而是一个很小的确定性解析器。每个模板登记自己的 `templateId`、允许的句式、必需槽位、禁止槽位、前置 Surface 条件和版本。例如“交换两个组件”模板的槽位是 `sourceType`、`targetType`，要求两个组件都在当前 Surface 中且各自只有一个未歧义实例。

处理顺序是：

```text
原始 Prompt
  → Unicode/空白/标点规范化
  → 识别受控动作（恢复、交换、应用某工作台）
  → 抽取槽位（组件、方向、目标模板）
  → 检查是否有额外子句、否定、冲突或歧义
  → 检查当前 Surface/Catalog/权限前置条件
  → 所有条件满足才返回 templateId，否则返回 no-match
```

例如：

| Prompt | 结果 | 原因 |
|---|---|---|
| `恢复默认工作台` | 命中 `restore-default-v3` | 动作完整，没有额外要求 |
| `把计算器和历史记录交换位置` | 可能命中 `swap-components-v1` | 两个组件均存在且实例唯一 |
| `恢复默认工作台，再加一个统计面板` | 不命中 | 存在模板未覆盖的附加要求 |
| `把右边那个面板移到左边` | 不命中 | “右边那个面板”可能对应多个组件，无法安全确定 |
| `把名为“蓝色背景”的组件放左边` | 不命中样式规则 | 需要先按 Catalog 组件名称消歧，不能只按“蓝色背景”关键词拒绝 |

没有完整匹配就走普通的单次 LLM 与能力元数据门控路径，模板匹配需要验证受控语法的完整匹配条件。

缓存命中也不是“语义相似就算命中”。服务端先把输入规范化，再计算类似下面的键：

```json
{
  "prompt": "把计算器放左边，历史记录放右边",
  "promptNormalized": "把计算器放左边历史记录放右边",
  "baseSurfaceHash": "sha256:...S1",
  "catalogVersion": "0.1",
  "effectiveCatalogHash": "sha256:...C9",
  "policyVersion": "0.1",
  "tenantId": "tenant-a",
  "permissionScope": "compose:default",
  "locale": "zh-CN",
  "templateVersion": "tpl-2026-09"
}
```

实际缓存键是上述字段的 canonical JSON 哈希。只有所有字段都一致、条目未过 TTL、结果状态为成功且缓存版本仍受当前策略允许，才算命中。以下任一变化都必须 miss：

Prompt 规范化只做可证明不改变含义的处理，例如 Unicode 统一、首尾空白、连续空白和约定标点；不会把“左边”和“右边”这类业务词做同义归并，也不会用 embedding 相似度命中。宁可少命中一次，也不能把相似但不同的布局意图当成同一个请求。

- 当前页面增删/重排，导致 `baseSurfaceHash` 改变；
- Catalog、能力策略、权限、租户或模板版本改变；
- Prompt 规范化结果不同；
- 缓存条目过期、损坏、曾经只是 timeout/429/5xx，或条目没有完整的校验元数据。

命中后取出历史通过校验的统一响应及 LayoutPlan，使用当前 Capability Policy、Compiler 和两侧 Validator 重新生成 `SurfaceSpec`。如果当前规则已经不接受，就丢弃缓存并继续主路径。

并发填充时还要防止“缓存击穿”：第一个 miss 的请求登记 `dedupKey → Future`，后续相同键等待同一个 Future；Future 失败时不写成功缓存，等待者得到同一个结构化错误。缓存和 in-flight 表都按租户/权限隔离，不能让 A 用户的页面结果被 B 用户命中。

### 缓存条件这么严格，还有没有价值

有，但价值边界要说准确：它不是为了让任意自然语言都高概率命中，而是服务四类重复性很高的场景。

1. **重复点击和客户端重试。** 用户双击、网络重连或 Qt 重试时，Prompt、页面和权限通常完全相同；精确缓存或 in-flight Future 可以避免再次付 Provider 费用。这个场景通常比“两个不同句子语义相似”更安全。
2. **高频固定工作台。** 真实业务中“恢复默认”“打开我的工作台”“把列表放左、详情放右”等操作会反复出现。它们还可以优先走模板，缓存作为模板未覆盖的重复请求的补充。
3. **Provider 故障时的安全回退。** 如果用户此前成功做过完全相同的布局，而这次 Provider 连接失败，精确缓存可以在重新校验后返回等价结果；这比拿相似 Prompt 猜一个布局可靠。
4. **削峰和合并。** 即使最终缓存命中率不高，`dedupKey → Future` 的 in-flight 合并也能在并发突发时把 100 个相同请求压成 1 次 Provider 调用。

缓存命中率本身不是唯一目标。评测会分别记录：`template_hit_rate`、`exact_cache_hit_rate`、`inflight_coalesced_rate`、Provider 调用减少量、节省的 `provider_total_ms` 和费用；如果实际业务中这些指标接近零，就删除缓存或缩小范围，不为了“有缓存”而保留复杂基础设施。

因此面试中可以直接承认：严格精确缓存不会覆盖所有自然语言，命中率可能不高；它的设计目标是安全地加速重复请求和故障回退，而不是替代语义理解。若未来需要更高命中率，必须先建立语义等价的规范化意图（例如先由确定性解析器得到 `swap(Calculator, History)`），再缓存这个规范化意图；在没有可靠 oracle 前，不引入模糊语义缓存。

### 追问：为什么不把失败请求自动改成最接近的布局？

`PB-048` 历史上返回合法 Column，但遗漏了“蓝色背景和自定义字体”的用户意图，形成语义 no-op。本轮固定模拟响应声明关闭能力并在 Parser 前拒绝，后验意图 oracle 属于评测断言。实际模型是否漏报关闭意图须由真实重放验证。

## 3. L0–L7 评测体系、数据和脚本

### 一句话回答

L0–L3 是每个 PR 都能离线重复的确定性门禁，L4 认证真实 QWidget，L5 才消耗真实 Provider 配额，L6 验证并发和故障恢复，L7 观察经过审批和脱敏的灰度指标。每层都有独立数据集、oracle 和指标；评测报告保留分子、分母、失败样本和环境元数据，不用一个漂亮百分比掩盖覆盖缺口。

### 每一层测什么

| 层级 | 内容 | 典型断言/指标 | 是否调用真实 Provider |
|---|---|---|---|
| L0 | Catalog、Registry、Schema、CMake、策略静态一致性 | 类型集合相等、版本匹配、未知字段拒绝 | 否 |
| L1 | 意图元数据、Parser、Compiler、Cache Key、Retry 的单元/属性测试 | 合法/非法边界、ID 稳定、重试次数、缓存不跨租户 | 否 |
| L2 | fake Provider、故障注入、Backend API | 每种 `stage/code/reason`、调用次数、降级顺序、页面不变 | 否 |
| L3 | Qt Validator、Renderer、测试 QWidget 和状态迁移 | `(id,type)` 复用、staging 原子提交、generation 拦截、销毁/焦点/输入保留 | 否 |
| L4 | 真实 QWidget 小批认证 | GUI 线程、parent/reparent、Service、native 依赖、几何和缩放 | 否 |
| L5 | 真实 Provider 概率评测 | 意图满足、受控拒绝、非法输出、no-op、组件选择、p50/p95/p99 | 是 |
| L6 | 目标并发、突发、慢 Provider、熔断恢复、soak | 吞吐、排队、在途/连接/内存上限、串线、取消和资源泄漏 | 通常 fake；候选发布可用受控 Provider |
| L7 | 灰度合成探针和聚合产品指标 | SLO、取消/重试、错误阶段、缓存命中、回归趋势 | 仅经审批的正常流量 |

### 数据集从哪里来，格式是什么

数据不是“让模型自己生成题目再自己判分”。来源有三类：

1. **需求和协议派生：** 从 Catalog、能力策略、LayoutPlan/SurfaceSpec Schema、异常矩阵逐项生成正例、边界和反例；每条有稳定 ID。
2. **历史缺陷和真实观察：** 例如 `PB-048` 语义 no-op、`PB-008` Provider 传输失败；保留原始历史版本，新行为另建 v2，不覆盖旧审计。
3. **业务评审语料：** 由项目/业务人员提供脱敏 Prompt、同义变形、歧义和近邻组件混淆样本；真实 Prompt 去除姓名、订单号、URL、token 等敏感字段，权限和租户使用合成 Fixture。

主语料 `composition-evaluation-v2.json` 的一条样本至少如下：

```json
{
  "id": "CE2-BOUNDARY-STYLE-001",
  "requirementIds": ["REQ-BOUNDARY-001"],
  "tags": ["boundary", "critical"],
  "prompt": "给页面设置蓝色背景和自定义字体",
  "locale": "zh-CN",
  "currentSurfaceFixture": "top-bottom.json",
  "catalogFixture": "default",
  "policyVersion": "0.1",
  "expected": {
    "outcome": "error",
    "code": "unsupported_capability",
    "stage": "intent",
    "reason": "appearance.style",
    "llmCalls": 1,
    "layoutPlanParserCalls": 0,
    "compilerCalls": 0,
    "rendererApplyCount": 0,
    "surfaceState": "unchanged"
  }
}
```

另有 `composition-state-sequences-v1.json`（成功→失败→恢复→再成功、取消/乱序、重复组件增删）、`composition-fault-matrix-v1.json`（fake Provider、缓存、模板、网络、Qt 工厂、业务 Service）和 `component-certification-v1.json`（真实 QWidget 的依赖、状态、尺寸和认证结果）。负载配置记录目标并发、突发倍数、慢 Provider 延迟和 soak 时长，不能只在命令行临时输入后不留档。

### Oracle 怎么判定

- **精确结构 oracle：** 七场景 smoke、批准模板要求完整的 Row/Column、顺序、weight、稳定 ID 和错误码。
- **约束 oracle：** 允许多个等价布局时，只约束必须/禁止组件、相对位置、祖先关系、允许轴、最大深度和权重比例。
- **状态/副作用 oracle：** 断言 Provider/Compiler/Renderer 是否应被调用、哪些 QWidget 必须复用、页面/主题是否不变、重试次数、缓存作用域和业务写 API 是否允许变化。

所有 surface 结果都必须先通过合同校验，但“合法 JSON”不等于满足意图。错误消息正文不是稳定断言，稳定的 `code/stage/reason` 才是。

### 指标如何计算，为什么不再报夸大的数字

每次报告都给 `count`、分子、分母、版本和置信区间；样本太少只报告观察值，不包装成稳定概率。核心指标为：

- `intent_satisfaction_rate = 满足全部意图 oracle 的支持样本数 / 支持样本总数`；
- `controlled_rejection_rate = 正确拒绝的越界样本数 / 越界样本总数`；
- `contract_valid_rate = 通过合同校验的结果数 / 有结果样本数`；
- `semantic_noop_rate = 要求变化但输出等价 Surface 的样本数 / 要求变化样本总数`；
- `state_preservation_rate = 保留断言全部满足的状态迁移数 / 要求保留的迁移总数`；
- `fallback_success_rate = 异常路径得到等价缓存/模板/备用结果或正确可操作错误的样本数 / 进入异常路径样本总数`；
- `selection_top_k_recall` 与 `final_selection_accuracy` 分开报告，区分候选召回错和模型最终选错；
- 时延按路径拆为 `feedback_ms`、`queue_ms`、`provider_total_ms`、`parse_compile_validate_ms`、`transport_ms`、`qt_validate_stage_ms`、`user_visible_total_ms`，分别给 p50/p95/p99/max。

因此，历史 `50` 样本中 `40` 份合法 Surface 只能称为合同基线，不能叫 80% 产品成功率；历史七场景的 `6 个支持成功 + 1 个正确拒绝` 是 smoke 结果，也不是大规模泛化准确率。简历中的 94.7%、100%、96.7% 等数字只有在对应 v2 数据集、固定 commit、Provider/model、重复次数、分母和完整报告都能复现时才可以使用；否则面试中应主动改称“目标或早期小样本观察值”，并给出当前可审计基线。

### 脚本如何跑，如何保证可复现

本地不调用外网的 PR 门禁示例：

```bash
python3 -m unittest discover -s backend/tests/unit -v
python3 -m unittest discover -s backend/tests/integration -v
python3 scripts/run_composition_regression.py --source-sample PB-048
python3 scripts/run_composition_regression.py
python3 scripts/generate_legal_surfaces.py --seed 20260821 --output /tmp/legal-surfaces.json
python3 scripts/run_surface_import_batch.py --seed 20260821
```

演进完成后的统一 runner 再按层执行（名称和参数写入仓库/报告，不依赖人工记忆）：

```bash
python3 scripts/run_composition_evaluation.py \
  --corpus shared/evaluation/composition-evaluation-v2.json \
  --mode offline --seed 20260918 --report reports/l0-l3.json

python3 scripts/run_fault_matrix.py \
  --cases shared/evaluation/composition-fault-matrix-v1.json \
  --report reports/fault-matrix.json

python3 scripts/run_load_profile.py \
  --profile shared/evaluation/load-profiles-v1.json \
  --profile-name target-concurrency --report reports/l6.json

python3 scripts/run_composition_evaluation.py \
  --corpus shared/evaluation/composition-evaluation-v2.json \
  --mode real --confirm-real-provider --max-real-requests 120 \
  --repeat 3 --report reports/l5-$(date +%Y%m%d).json
```

真实 Provider 命令必须先通过 L0–L4，显式确认请求数和预算；中断运行标记 `incomplete`，不计入通过。报告保存源码 commit、corpus/Schema/Catalog/策略版本、Provider/model、temperature、timeout、并发、硬件/部署、seed、开始/结束时间和 `apiKeyRecorded=false`。

### 追问：这些数据可靠吗？

可靠性不是由百分比大小决定，而是由证据链决定：样本有稳定 ID 和版本，期望由业务/协议先定义，runner 固定 seed 并保存失败样本，真实 Provider 结果不混入 fake 结果，报告保留分母和环境，敏感信息经过脱敏。当前历史数据能证明 Demo 合同和已知缺陷，不足以证明生产级泛化；完成 v2 后，我仍会把 L0–L4 的确定性结论和 L5 的概率结论分开，把“观察值”与“发布门禁”分开。

## 最后可直接复述的总结

“我的设计重点不是让 LLM 更自由，而是让它在一个可拒绝的边界内工作。并发上用共享异步连接池、有界 Semaphore、全局/单用户限流和绝对 deadline，避免慢 Provider 把资源拖垮；一致性上用 requestId、generation、base revision 和 staging 原子提交，避免乱序和晚到覆盖。异常按阶段归责，只对可证明的瞬态故障有限重试，模板、精确缓存、熔断和已认证备用路径都必须重新过同一套校验。评测从 L0 到 L7 分层，先用离线合同和故障注入证明确定性，再用真实 Provider、负载和灰度证明概率与容量。历史数字我会带上分母和边界，不把合法 JSON 或小样本观察包装成产品成功率。”
