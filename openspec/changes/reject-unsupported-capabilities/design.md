## Context

当前 `/compose` 直接把原始 Prompt、current Surface 和 Effective Catalog 交给 LLM Adapter。Provider 只能返回 LayoutPlan，后续 Parser、Compiler、Python/Qt Validator 和 Renderer 能证明结果符合封闭合同并可安全提交，却无法证明 Provider 是否遗漏了原始 Prompt 中无法表达的要求。

`PB-048` 请求修改蓝色背景和自定义字体。Provider 丢弃样式意图并返回与原页面等价的合法 Column，现有链路因此形成假成功。项目已有的 SurfaceSpec 封闭 Schema、双重校验和事务式 Renderer 均按职责正常工作，不应通过增加样式字段、放宽校验或改写 Renderer 修复该问题。

本 change 是异常体系的第一个 MVP，只补齐已确认的能力判定缺口。统一错误合同、PlanningOutcome、异步 Provider、并发准入、缓存、重试、熔断和完整意图后验检查由后续独立 change 承担。

## Goals / Non-Goals

**Goals:**

- 使用版本化、服务端权威的能力策略区分当前开放与关闭的编排能力。
- 在 Provider 调用前高精度识别明确的关闭能力请求，修复 `PB-048`，减少无意义的模型调用。
- 对支持与关闭能力混合的 Prompt 整体拒绝，保证一次编排的原子语义。
- 保持现有协议、稳定 ID、Qt Validator、Renderer 和业务 QWidget 行为不变。
- 为新错误提供兼容的结构化响应、中文提示和可重复的回归证据。

**Non-Goals:**

- 不让系统支持颜色、字体、QSS、Action、代码修改、数据请求或新布局类型。
- 不在本 change 引入 PlanningOutcome、第二次 LLM 分类或通用自然语言理解器。
- 不保证穷举识别所有关闭能力的自然语言表达；无法高置信判定的输入保持 `unknown` 并沿用现有 Provider 路径。
- 不修改 LayoutPlan、SurfaceSpec、Component Catalog Schema 或 Renderer。
- 不处理 Provider 长尾、并发、缓存、重试、熔断、真实组件迁移和组件候选召回。

## Decisions

### 1. 增加独立、封闭的能力策略

在 `shared/protocol/` 增加版本 `0.1` 的 JSON 能力策略。顶层只允许 `policyVersion` 和 `capabilities`；每个能力只允许稳定名称与 `enabled` 状态。当前能力集合为：

- 开放：`component.select`、`component.add-remove`、`layout.row-column`、`layout.gap-align-justify-weight`；
- 关闭：`appearance.style`、`behavior.action`、`code.modify`、`data.request`、`layout.grid-dock-splitter-wrap-overlay-responsive`。

应用启动时加载并封闭校验策略，随后作为只读快照使用。策略缺失、版本不支持、字段多余、能力重复或必要能力缺失时失败关闭，不允许在没有能力边界的情况下继续调用 Provider。

选择独立策略而不是扩展 Catalog，是因为 Catalog 回答“允许哪些业务组件”，能力策略回答“允许对组件做什么”。选择 JSON 文件而不是散落常量，是为了让策略版本进入测试和诊断；MVP 不增加运行时热更新或通用规则配置。

### 2. Intent Guard 使用确定性、高精度三态判定

后端新增无 I/O 的 Intent Guard，输入为原始 Prompt、Effective Catalog 和能力策略快照，输出为：

- `supported`：只识别到开放能力；
- `unsupported`：高置信命中一个或多个关闭能力；
- `unknown`：信息不足或表达存在歧义，继续现有 Provider 路径。

关闭能力规则匹配“正向动作 + 能力对象”，而不是单关键词。例如“设置/改成 + 背景/字体/颜色/QSS”命中 `appearance.style`；否定作用域中的“不要修改字体”不命中；已注册组件 type、description 或未来别名包含“背景/脚本”等词时，仅执行排列动作不得误拒绝。

选择确定性规则，是因为 `PB-048` 已有明确、可测试的语言形态，且 Provider 不是信任边界。拒绝所有 `unknown` 会误伤正常编排；增加第二次 LLM 分类则会扩大费用、延迟和不确定性，因此均不采用。

### 3. 混合意图整体拒绝

只要 Intent Guard 高置信识别出任一关闭能力，本次请求整体不应用。Guard 可以同时记录检测到的开放能力，但不会拆分 Prompt、自动删除越界子句或提交可支持部分。

这是页面级原子提交语义在意图层的延伸。若未来需要“预览并应用可支持部分”，必须另行设计用户确认合同。

### 4. 在 `/compose` 最前置接入且保持错误兼容

`/compose` 在调用 LLM Adapter 前执行 Guard：

```text
Prompt + Effective Catalog + Capability Policy
                     │
                     ▼
                Intent Guard
          ┌──────────┼──────────┐
          │          │          │
    unsupported   supported   unknown
          │          └────┬─────┘
          ▼               ▼
   structured error   existing Provider
                      -> Parser -> Compiler
```

明确的非布局关闭能力返回 HTTP 422，错误至少包含现有兼容字段 `code/message/diagnostics`，并增加 `stage="intent"`、`reason=<capability>`、`retryable=false`。`code` 为 `unsupported_capability`。

为保持现有规格和客户端兼容，若命中的关闭能力全部属于现有协议外布局集合，则继续返回 `unsupported_layout`；只要同时包含样式、行为、代码或数据等非布局关闭能力，则返回 `unsupported_capability`。两种结果都不调用 Provider 或 Compiler。

本 change 不引入 PlanningOutcome，因此 Guard 判为 `supported` 或 `unknown` 时，Provider 仍按现有合同返回 LayoutPlan。

### 5. Qt 只扩展诊断，不扩展渲染能力

CompositionClient 已在非 2xx 响应时停止并发出 `compositionFailed`，因此无需修改 Renderer。HostShell 只增加 `unsupported_capability` 的中文映射，说明当前仅支持注册组件的排列组合、具体能力暂不支持、界面和主题未改变。

错误后恢复现有按钮状态，用户能够立即提交下一条合法请求。诊断区继续保留稳定错误码和后端 message，不从自然语言 message 推断客户端行为。

### 6. v1 审计不改写，新增最小 v2 回归

`provider-regressions-v1` 记录的是历史观察，不修改其 `expectedErrorCode`。新增最小 v2 回归记录 `PB-048` 的新合同，并由离线 runner 或集成测试断言：Provider 调用数为 0、Compiler 调用数为 0、Renderer 应用数为 0、Surface 字节和宿主主题不变。

首批测试覆盖每类关闭能力的直接表达，并重点覆盖样式的同义表达、否定表达、混合意图、组件名称碰撞和 Prompt injection。完整 15–20 条 critical smoke 与 v2 评测平台属于后续评测 change；本次只建立足以证明新功能的最小回归。

## Risks / Trade-offs

- **[规则漏判]** 复杂或新颖的越界表达可能进入 Provider并再次形成 no-op。→ 本次明确将其记录为 `unknown`，后续以 PlanningOutcome 和意图后验检查补齐；已知漏判先加入回归再扩展规则。
- **[规则误拒绝]** 关键词可能出现在否定句或合法组件名称中。→ 必须匹配动作与对象、处理最小否定作用域，并用 Effective Catalog 做名称碰撞测试；单独报告误拒绝。
- **[中英文表达增长]** 规则集合可能逐渐演变成难维护的自然语言系统。→ 只吸收真实缺陷和高置信表达；当 `unknown` 或误拒绝超过后续评测门禁时，改由独立 change 评估 PlanningOutcome 或分类器。
- **[新错误码兼容]** 旧客户端不了解 `unsupported_capability`。→ 保留现有错误字段，当前 HostShell 同步增加映射；协议外布局继续使用 `unsupported_layout`。
- **[策略文件故障]** 缺失或损坏会阻止编排。→ 启动时失败关闭并给出明确诊断，默认 Surface、业务组件和文档操作不依赖该策略；不得静默跳过 Guard。

## Migration Plan

1. 增加能力策略文件、封闭加载器和静态一致性测试，不接入请求路径。
2. 实现 Intent Guard 及样式、其他关闭能力、否定、混合和名称碰撞单元测试。
3. 在 `/compose` 前置接入 Guard，增加 Provider/Compiler 零调用与现有合法请求不回归的集成测试。
4. 增加 HostShell 中文映射和“错误后下一次合法请求仍可提交”的 Qt 冒烟测试。
5. 新增 v2 最小回归并保持 v1 文件字节不变，运行 backend 全量测试、两套 GCC/Qt frontend CTest、源码策略检查；涉及 UI 文案时追加单窗口 UI smoke。

本 change 不迁移持久化数据，也不改变 Surface 文档。若需要回滚，可整体撤销 Guard 接线、策略加载和新错误映射；回滚后现有 LayoutPlan/SurfaceSpec 与旧客户端仍可工作，但 `PB-048` 假成功风险会重新出现。

## Open Questions

当前没有阻塞实施的问题。PlanningOutcome 的形态、完整统一错误合同和业务 SLO 均明确留给后续 change，不在本次实施中提前决定。
