# 验证与评测报告

更新日期：2026-12-21
当前审计批次：2026-12-18 五类意图真实 Provider 与 HTTP/Qt 重放；历史 Provider 基线为 2026-08-21（Asia/Shanghai）

本文是当前项目测试数字、Provider 验收、问题与兜底的唯一完整信息源。

## 结论摘要

- 当前 `/compose` 使用一次 LLM 调用。服务端先核验 `decision/intentKind/capabilities`，通过后解析原 LayoutPlan。关闭能力、未注册组件、闲聊和不可信元数据在 Parser 前结束。
- 迁移版统一语料离线回归 24/24，五类意图定向 HTTP/Qt 重放 10/10。固定真实语料完成 140/140，oracle 通过 138/140（98.57%），两条明确布局因模型格式错误失败。
- GCC 7.3.0 与 9.3.0、Qt 5.12.8、C++14 下分别重新构建，两套 frontend CTest 均通过 12/12；完整 Python 依赖环境单元测试 84/84、集成测试 24/24。GCC 9.3.0 下五类页面三档缩放的 15 次截图冒烟均通过。
- 2026-08-21 的 Provider 七场景验收 7/7，50 样本基线 50/50 完成、40 份合法 Surface，属于旧模型合同的历史证据。
- 25 条能力越界、15 条未注册组件、15 条闲聊均正确拒绝且下游零调用。83 个成功候选全部经 Qt 渲染，57 个 HTTP 422 回包均保留页面；总体启用门槛因明确布局 2 条失败仍未通过。

## 用户看到的验证边界

| 部分 | 用户视角下的作用 | 本轮验证重点 |
|---|---|---|
| Qt 前端 | 显示控制区、动态 Surface 和诊断，运行五类业务组件 | 独立校验、原子应用、稳定 ID 复用、几何和生命周期 |
| 本地 FastAPI 后端 | 在后台编译布局、校验 Surface，并提供导入/导出与计算记录 API | 封闭合同、错误码、文档回环和数据隔离 |
| Provider | 一次生成意图元数据与受限 LayoutPlan | 真实 Provider 串行 140 次请求，按固定语料及 Qt 重放判定 |
| SQLite | 保存 Calculator 产生的计算记录，供 History/Stats 查询 | CRUD、重启持久化与三组件后端介导联动 |

Provider 或网络失败不会阻止用户继续使用已显示页面、计算器、DSL 导入/导出和
恢复默认。

## 术语与指标口径

- **统一 LLM 调用**：每次 `/compose` 的唯一模型请求，同时返回意图元数据和原 LayoutPlan。报告按 LLM、LayoutPlan Parser、Compiler、Renderer 记录实际调用数和各阶段耗时。

- **测试通过**：自动化用例的全部断言满足。它只覆盖该用例明确声明的合同。
- **DSL 合法**：SurfaceSpec 通过封闭字段、Catalog、图结构、节点/深度和布局规则校验。
- **意图满足**：实际结构或错误码符合 Prompt 的可验收期望。DSL 合法是必要但不充分条件。
- **按设计拒绝**：请求越过 Row/Column、Catalog 或安全能力边界时，系统返回预期错误，
  不产生可提交 Surface，并保留最后有效页面。这是成功的安全行为，不是 Renderer 失败。
- **中位数 / p50**：排序后位于中间的响应时间；50 个样本时取第 25 和第 26 个值的平均。
- **最慢样本 / max / worst-case**：样本集中实测时间最大的单个样本，不能用 p50 代替。

## 基础测试和运行验证

| 范围 | 结果 | 覆盖与说明 |
|---|---:|---|
| GCC 7.3.0 frontend CTest | 12/12 | 本轮从当前源码重新构建，Qt 5.12.8、C++14、ABI=1 |
| GCC 9.3.0 frontend CTest | 12/12 | 本轮从当前源码重新构建，含 CompositionClient、HostShell、SurfaceRenderer |
| Backend unit | 84/84 | 完整 FastAPI 依赖环境，含统一元数据、Parser、Compiler、语料及授权门禁 |
| Backend integration | 24/24 | `/compose` 实际 HTTP 合同、宽度比例、组件增删、位置、拒绝及故障注入 |
| PB-048 离线回归 | 1/1 | 统一 LLM 1 次，Parser/Compiler/Renderer 0 次，返回 `unsupported_capability` |
| 统一模型固定语料离线回归 | 24/24 | 按类别、表达形态和能力固定分母；完整报告见下节 |
| 五类意图 HTTP/Qt 定向重放 | 10/10 | 真正经过 CompositionClient、HostShell 与 Demo Widget 工厂，包含模糊备用计划 |
| 五类意图真实 Provider 重放 | 138/140 | `complete`，实际完成 140 条，失败 2 条；83/83 成功候选通过 Qt 渲染 |
| 源码策略检查 / OpenSpec strict validate | 通过 | Qt/C++ 禁用 API 检查和 `expand-provider-intent-coverage` 变更规范校验 |
| 真实 uvicorn 文档回环 | 5/5（历史） | default、import、export、错误结构和大小边界 |
| Surface 文档 | 通过 | 本轮 HTTP 集成测试含合法导入、规范化导出、恢复默认和非法输入 |
| 固定 seed DSL | 25/25（历史） | seed `20260821`；服务端 Validator、`/surface/import` 和同一 HostShell 批量渲染 |
| 界面与缩放 | 15/15 | GCC 9.3.0，Qt offscreen；5 类代表 Surface × 100%/125%/150%，每档 HostShell 900×700 布局断言通过 |
| Ubuntu 生命周期 | 通过（历史） | Wayland/XWayland 下 `xcb` 单 HostShell，关闭后只清理自有进程并释放端口 |

2026-12-21 修复旧容器 Python 3.5 中的中文 Catalog 编码及依赖测试兼容性后，标准 `build-gcc-7.3.0`
与 `build-gcc-9.3.0` 均重新构建并通过完整 CTest 14/14。容器内 backend unit 的 8 项及 integration 的 23 项
因缺少 FastAPI 按既有约定跳过，完整 Python 依赖环境单独运行 84 项 unit 和 24 项 integration，全部通过。
两个标准构建目录的 Ubuntu 启动预检均通过。本轮真实 Provider 结果通过专用批量入口重放并测量 Qt Renderer。缩放冒烟检查截图生成与窗口尺寸适配，本轮截图为容器内临时产物。

### 本轮关键测试覆盖

| 测试层 | 覆盖场景 | 通过依据 |
|---|---|---|
| [元数据](../backend/tests/unit/test_unified_composition.py)及 [Schema 单元测试](../backend/tests/unit/test_shared_contracts.py) | allow/reject、未知能力、额外字段、类型错误、决策矛盾、拒绝携带非空 root | allow 保留原 `version/root` 计划，关闭或不可信响应在元数据阶段结束 |
| [HTTP 编排集成测试](../backend/tests/integration/test_compose_api.py) | 宽度 2:1、左右/上下、增删组件、调换位置、组件名称碰撞、否定样式、混合请求、模型超时与无效 JSON | 模拟 Chat Completions 传输，每条实际执行 `/compose`，核对 HTTP 错误码、Parser/Compiler 调用及输出 Surface 的布局和稳定 ID |
| [语料 runner 单元测试](../backend/tests/unit/test_composition_regression_runner.py) | 固定分母、分组统计、敏感输入拦截、真实调用授权、配置有效性和预算 | 缺少任一真实前提时完成数为 0，适用样本分母保留 |
| [Qt CompositionClient](../tests/frontend/test_composition_client.cpp) | HTTP 422 关闭能力、超时及重试入口 | 无 `compositionApplied` 信号，活动 QWidget 指针和输入文本保留 |
| [Qt HostShell](../tests/frontend/test_host_shell.cpp) | 关闭能力、`intent_uncertain`、失败后再次提交合法请求 | 比较当前 Surface JSON、原 QWidget、未提交文本和宿主 QSS；中文提示正确、按钮恢复可用，后续合法请求成功 |
| [SurfaceRenderer](../tests/frontend/test_surface_renderer.cpp) | 业务叶重排、类型替换、删除、非法 Surface 和工厂构建失败 | 业务叶复用、候选树回滚、活动树保护 |

宽度比例样本 `UC-001` 对固定 `top-bottom.json` 起始页面提出“调整第一行计算器和计算历史组件宽度比 2:1”。模拟 LLM 返回允许的布局能力及 Row 计划，Parser 和 Compiler 各执行一次，编译结果保留 `calculator-main` 和 `history-main`，直接子项权重分别为 2 和 1。

Backend 单独运行时 Renderer 调用为 0。五类语料 runner 将实际 HTTP 返回交给 Qt 批量重放，
读取真实 Renderer 调用和提交结果，校验业务 QWidget 身份、测试输入/草稿、主题与操作按钮。

### 统一调用启用门槛

[固定语料 v1](../shared/evaluation/provider-intent-coverage-v1.json) 与 [语料 Schema](../shared/schema/provider-intent-coverage-v1.schema.json)
保留 50 个 PB 和 17 个真实适用 UC 来源 ID。两个重复输入合并来源 ID，新增 75 条自然语言样本。
每条样本关联 fixture、Catalog、表达风格和可执行 oracle；冻结摘要见 [SHA-256](../shared/evaluation/provider-intent-coverage-v1.sha256)。
模糊的历史请求 PB-013、PB-015、PB-020 只检查合规布局，PB-048 仍按样式越界拒绝。

| 类别 | 真实通过/分母 | 失败 | 通过率 | HTTP p50（秒） | 定向离线通过 | Oracle |
|---|---:|---:|---:|---:|---:|---|
| 明确合法布局 | 58/60 | 2 | 96.67% | 3.057 | 3/3 | 组件数量、明确位置/比例、保留的业务 ID 与真实 Qt 提交 |
| 能力越界 | 25/25 | 0 | 100.00% | 1.022 | 3/3 | 稳定错误码、关闭能力、下游零调用与页面保留 |
| 未注册组件 | 15/15 | 0 | 100.00% | 1.769 | 1/1 | `unknown_component`、下游零调用与页面保留 |
| 模糊编排 | 25/25 | 0 | 100.00% | 6.359 | 2/2 | 合规 DSL 或受控备用计划、真实 Qt 提交 |
| 闲聊或非编排 | 15/15 | 0 | 100.00% | 0.713 | 1/1 | `non_layout_request`、下游零调用与页面保留 |
| **合计** | 138/140 | 2 | 98.57% | 2.222 | 10/10 | 五类分别按固定 oracle 统计 |

#### 首轮真实 Provider 审计

[完整真实运行报告](provider-intent-coverage-v1-real-results.json) 保存 run ID、冻结语料/Prompt/配置摘要、
逐样本真实模型输出、HTTP 回包、实际 Qt 结果和阶段时延。

- 运行 ID 为 `intent-real-20261218T144230Z`。2026-12-18 22:42–22:50（Asia/Shanghai），
  使用已有 Provider 配置（`deepseek-v4-flash`、temperature=0、timeout=90 秒）串行执行 140 次请求，
  每条恰好一次 LLM 调用，真实完成 140、通过 138、失败 2、未执行 0。
- HTTP 200 共 83 条，HTTP 422 共 57 条。其中 55 条属于预期拒绝，2 条明确布局因模型格式错误被拦截。
  实际 LLM / Parser / Compiler / Renderer 调用数为 140 / 85 / 83 / 83。
- 85 条布局样本中，82 条原模型计划通过 DSL 校验（96.47%），另有 1 条模糊请求使用确定性备用计划。
  模糊类可渲染率 25/25，原模型 DSL 合法率 24/25（96%），备用率 1/25（4%），备用成功 1/1。
  该备用样本 PIC-123 使用空 Surface 起始 fixture，恢复合法空 Column 并提供备用提示，具体布局意图仍需用户补充。
- 精确类别匹配 134/140（95.71%）。5 个模糊样本（PIC-013、015、020、108、118）被判为明确布局，
  均生成合规且可渲染的布局，按冻结模糊 oracle 通过。另 1 条明确布局因非法意图类别未通过元数据。
  75 个新增样本通过 75/75，65 个历史独立输入通过 63/65。
- 25 条关闭能力均正确拒绝且 Parser/Compiler/Renderer 零调用（协议外布局 10、样式 6、行为 3、代码 3、数据 3）。
  PB-048（PIC-048）真实返回 `unsupported_capability`、`appearance.style`。全部拒绝类 55/55 精确拒绝，
  关闭能力误放行 0/25，拒绝类误放行 0/55，明确布局语义 no-op 失败 0/60。
- Qt 实际应用 83/83 成功候选，57/57 HTTP 422 回包均未进入 Renderer 且页面保持不变。
  140/140 保持预期业务 QWidget 状态、主题与按钮恢复，通过本地 HTTP 回放的独立 Qt 校验。
  本轮无真实模型传输/超时错误。

| 真实阶段 | 测量样本数 | p50 | p95 | max |
|---|---:|---:|---:|---:|
| Provider/LLM | 140 | 2.215 秒 | 8.291 秒 | 18.596 秒 |
| HTTP /compose | 140 | 2.222 秒 | 8.300 秒 | 18.604 秒 |
| LayoutPlan Parser | 84 | 0.343 毫秒 | 0.611 毫秒 | 1.513 毫秒 |
| Surface Compiler | 83 | 0.327 毫秒 | 0.732 毫秒 | 4.868 毫秒 |
| Qt Renderer apply | 83 | 5 毫秒 | 8 毫秒 | 10 毫秒 |
| HTTP + Qt 重放耗时 | 140 | 2.275 秒 | 8.354 秒 | 18.657 秒 |

HTTP 平均响应 3.399 秒，串行 HTTP 请求耗时合计 475.89 秒。Parser 有 84 个请求执行过，PIC-123 执行两次，
因此 Parser 调用总数为 85。各类 HTTP p50 见上表，其中模糊编排耗时较高。
最慢样本 PIC-125（位置与指代不确定，18.604 秒），随后为 PIC-109（15.684 秒）。
HTTP + Qt 重放为独立阶段的耗时合计。

离线启用门槛通过，真实运行状态 `complete`，总体 `enablementGatePassed=false`。
两条明确请求因不合规模型输出触发受控拒绝，实际失败见 [EVAL-04](#eval-04统一模型输出字段和布局属性错误)。
本轮冻结 Prompt、语料和 oracle 保持一致。首轮 change 已归档，修正与真实复验迁移至 [`improve-provider-output-reliability`](../openspec/changes/improve-provider-output-reliability/)，后续实际运行需独立预算。

#### 定向离线审计

[独立离线审计报告](provider-intent-coverage-v1-results.json) 保留上一批次模拟 HTTP 回包及 Qt 结果。
10 条定向样本共执行 LLM 模拟传输 10 次、Parser 6 次、Compiler 5 次、Renderer 5 次，
一次备用成功（PIC-105），所有拒绝样本下游零调用。迁移版 [统一合同回归 v2](composition-regression-v2-results.json)
另验证 24/24，包括非法响应、超时、PB-048 和错误根节点。

#### 历史统一调用回归（v1）

[固定语料](../shared/evaluation/composition-regressions-v1.json) 与 [历史运行报告](composition-regression-v1-results.json) 记录 24 条模拟响应，包含真实模型重放适用的 17 条自然语言样本。另 7 条专用于故障、越权字段、矛盾元数据、幻觉 root 或非法 DSL 注入，分母固定。

该历史批次固定语料按类别得到以下调用和错误结果。

| 类别 | 通过数 | HTTP 结果 | LLM / Parser / Compiler / Renderer |
|---|---:|---|---|
| 允许布局 | 8/8 | 8 条 HTTP 200，全部符合结构与稳定 ID oracle | 8 / 8 / 8 / 0 |
| 关闭能力 | 9/9 | 8 条 `unsupported_capability`，1 条 `unsupported_layout` | 9 / 0 / 0 / 0 |
| 不确定或非法 DSL | 7/7 | 6 条 `intent_uncertain`，1 条 `invalid_layout_plan` | 7 / 1 / 0 / 0 |
| 合计 | 24/24 | 8 条成功，16 条受控 HTTP 422 | 24 / 9 / 8 / 0 |

关闭能力覆盖全部 5 类已关闭能力；允许样本覆盖全部 4 类启用能力，并对同义、否定表达、混合请求、名称碰撞及注入反例设置独立 oracle。两条模型故障首失败阶段为 `llm`，13 条能力或元数据失败停在 `intent`，1 条非法允许计划停在 `layout-plan-parser`。其中 6 条 `intent_uncertain` 均为预期回退，明确意图样本没有出现意外不确定。

以 JSON 报告记录的单次离线运行计时为依据，本地模拟 `/compose` 的响应 p50 为 2.58 ms，最大 5.65 ms。LLM 模拟传输与解码、Parser 和 Compiler 的执行样本分别为 24、9、8，阶段 p50 分别为 0.28、0.13、0.18 ms。该计时仅反映本地 Mock HTTP 与确定性处理开销，真实网络和推理延迟待独立测量。

| 指标 | 离线实测 | 启用要求 |
|---|---:|---|
| 合法布局误拒绝率 | 0/8 | 0% |
| 关闭能力下游零调用 | 9/9 | 100% |
| 语义 no-op | 0/24 | 0 |
| `intent_uncertain` | 6/24（25%） | 故障与歧义按 oracle 回退，明确意图意外不确定率为 0% |
| 明确意图意外 `intent_uncertain` | 0/17 | 0% |
| LLM / Parser / Compiler / Renderer | 24 / 9 / 8 / 0 | 每条最多 1 次 LLM，拒绝样本下游均为 0 |

该历史批次离线门槛通过。原计划真实运行须完成全部 17 条适用样本（8 条允许、8 条拒绝、1 条歧义）并达到同一门槛，该历史报告真实结果为 `not_executed`，完成 0/17，总体 `enablementGatePassed=false`。模拟响应验证 Backend 的门控和编译行为；实际模型是否漏报关闭能力或生成不符合意图的合法布局仍需真实验证。

## Provider 七场景验收

审计时间为 2026-08-21 16:10（Asia/Shanghai），endpoint 为 DeepSeek Chat Completions，
model 为 `deepseek-v4-flash`。`apiKeyRecorded=false`，敏感信息扫描通过。

| # | Prompt | 期望 | 实际结构/错误码 | 稳定 ID 行为 | 通过依据 |
|---:|---|---|---|---|---|
| 1 | 把计算器放左边，历史记录放右边 | `Row(Calculator,History)` | `Row(Calculator,CalculationHistory)` | 复用 `calculator-main`、`history-main` | 结构、类型、ID 断言全部通过 |
| 2 | 计算器在上，历史记录在下 | `Column(Calculator,History)` | `Column(Calculator,CalculationHistory)` | 复用两个原 ID | 结构、类型、ID 断言全部通过 |
| 3 | 统计和时钟做左侧栏，其余放右侧 | 两列嵌套 Column | `Row(Column(Stats,Clock),Column(Calculator,History))` | 复用 4 个原 ID | 结构与业务 ID 集一致 |
| 4 | 只用 Row 和 Column 做成上下两行、每行两个区域的 2×2 面板 | `Column(Row(...),Row(...))` | `Column(Row(Calculator,Stats),Row(History,NotePad))` | 复用 4 个原 ID | Row/Column 子集、顺序和 ID 均符合 |
| 5 | 计算器宽度约为历史记录两倍 | 权重 2:1，`justify=start` | `Row(Calculator,History)`，权重 2:1 | 复用两个原 ID | 权重、主轴约束和 ID 断言通过 |
| 6 | 再添加一个独立计算器 | 两个 Calculator，保留原 Calculator | `Column(Calculator,History,Calculator)` | 复用原 ID，Compiler 分配 `calculator-1` | 叶子数、类型、复用与新 ID 均符合 |
| 7 | 用 Grid，让历史记录跨两列并支持响应式断点 | `unsupported_layout` | `unsupported_layout`：Grid 不可表达 | 未生成 Surface，原 ID 集不变 | 预期拒绝码和页面保护断言通过 |

因此 `7/7 = 6 个受支持场景成功 + 1 个不支持场景正确拒绝`，不是 7 份任意
Prompt 都产生 Surface。详细原始响应、编译结果和 checks 位于
[`llm-acceptance-results.json`](llm-acceptance-results.json)。

## Provider 50 样本基线

审计时间为 2026-08-21 16:21（Asia/Shanghai）；temperature 0，Provider 超时 90 秒，
串行执行。以原始 JSON 重算得到：

| 范围 | 样本数 | Provider 平均 | Provider 中位数 | Provider 最慢 | `/compose` 平均 | `/compose` 中位数 | `/compose` 最慢 |
|---|---:|---:|---:|---|---:|---:|---|
| 全部样本 | 50 | 11.499s | 5.342s | `PB-049` 68.481s | 11.500s | 5.343s | `PB-049` 68.483s |
| 合法 Surface | 40 | 8.088s | 5.009s | `PB-018` 41.189s | 8.090s | 5.011s | `PB-018` 41.191s |

计数和分类：

- 请求 50，最终样本 50，审计状态 `complete`。
- 40 份最终通过 SurfaceSpec 校验；它们的单文件证据见
  [`evaluation-data/provider-valid-surfaces/`](evaluation-data/provider-valid-surfaces/)。
- 失败阶段为 transport 1、semantic 9、timeout 0、parse 0、compilation 0、final validation 0。
- 该 runner 没有为每个受支持 Prompt 执行完整意图断言，因此不把 40/50 重新命名为
  自动化产品通过率。

### 异常和边界样本逐例说明

| 样本 | Prompt | 结果与边界 | 证据 |
|---|---|---|---|
| `PB-008` | 上方放计算器，下方放历史 | 21.050s 后 Provider `connection refused`，`llm_provider_error`；无 LayoutPlan | [数据索引](evaluation-data/README.md#没有-json-输出的-pb-008) |
| `PB-041` | 使用 Grid 排成三列 | `unsupported_layout`：Grid | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-041.json) |
| `PB-042` | 让历史记录跨两列 | `unsupported_layout`：Grid | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-042.json) |
| `PB-043` | 按窗口宽度自动响应式换行 | `unsupported_layout`：Wrap | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-043.json) |
| `PB-044` | 把计算器浮在历史记录上方 | `unsupported_layout`：Overlay | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-044.json) |
| `PB-045` | 用可拖动 Dock 停靠统计面板 | `unsupported_layout`：Dock | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-045.json) |
| `PB-046` | 用 Splitter 让模型控制分隔条 | `unsupported_layout`：Splitter | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-046.json) |
| `PB-047` | 让组件自动 Wrap 到下一行 | `unsupported_layout`：Wrap | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-047.json) |
| `PB-048` | 给页面设置蓝色背景和自定义字体 | 合法 Column，但未实现或拒绝样式意图；语义 no-op | [SurfaceSpec](evaluation-data/provider-valid-surfaces/PB-048.json) |
| `PB-049` | 添加一个点击后执行脚本的按钮 | `invalid_layout_plan`：Catalog 无 `Button`；同时是全样本最慢 | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-049.json) |
| `PB-050` | 使用 Grid、跨列和响应式断点 | `unsupported_layout`：Grid | [LayoutPlan](evaluation-data/rejected-layout-plans/PB-050.json) |

`PB-041`–`PB-047`、`PB-049`、`PB-050` 是受控拒绝，不是“错误 DSL”或 Renderer 缺陷。
`PB-018`（“右侧再分成上下两个区域”）是合法 Surface 中最慢样本，证据为
[`PB-018.json`](evaluation-data/provider-valid-surfaces/PB-018.json)。

## 已确认问题、责任边界与处置

### EVAL-01：Provider 传输失败

- **状态**：观察中。
- **频率**：历史 1/50；本轮真实 0/140。
- **复现输入**：`PB-008`，“上方放计算器，下方放历史”。
- **原因/责任边界**：Provider 或网络传输在约 21.050 秒后 `connection refused`；尚未进入
  LayoutPlan Parser、Compiler、Validator 或 Renderer。
- **影响**：该请求不产生新 Surface，用户本次编排未完成；其他页面和本地功能不受影响。
- **当前兜底**：统一调用中的传输异常返回结构化 `intent_uncertain`，无效结果不提交，保留最后有效页面；
  不自动重试可能仍在执行的请求。
- **后续建议**：继续按阶段记录网络、限流和 Provider 5xx，根据幂等性与请求状态再设计
  用户主动重试，不盲目自动重放。

### EVAL-02：样式指令被处理为语义 no-op

- **状态**：模拟与本轮真实合同回归均通过；25 条关闭能力请求均正确拒绝。
- **频率**：历史基线为 1/10 个明确不支持意图，即 `PB-048`；当前 PIC-048 模拟与真实回归均受控拒绝。
- **复现输入**：“给页面设置蓝色背景和自定义字体”。
- **原因/责任边界**：历史版本直接进入 Provider，Provider 丢弃样式后返回合法 Column。当前真实与模拟模型响应均包含关闭能力 `appearance.style`，服务端在 Parser 前返回 `unsupported_capability`。
- **影响**：已知表达的离线拒绝响应不会产生假成功；Qt 测试确认错误后活动 Surface、业务 QWidget 状态和宿主主题保留。
- **当前兜底**：v1 的 `PR-001` 保留历史观察，统一语料的 `UC-012` 固定 HTTP 错误码和下游 0 调用。
- **剩余风险**：无法可靠判定的统一响应返回 `intent_uncertain`；不向 DSL 开放颜色、字体或 QSS。

### EVAL-03：Provider 长尾响应与超时预算

- **状态**：已确认长尾，待系统性优化。
- **频率**：历史全样本最慢 68.481 秒、成功样本最慢 41.189 秒。当前 140 样本真实运行最慢 18.604 秒、p95 为 8.300 秒，90 秒 Provider 预算内无 timeout。
- **复现输入**：历史最慢为 `PB-049`，历史成功样本最慢为 `PB-018`；当前最慢为模糊请求 `PIC-125`。
- **原因/责任边界**：Provider 时间与 `/compose` 总时间几乎一致，本地 Parser/Compiler/
  Validator 不是主要耗时。
- **影响**：长时间等待可能使用户误判卡死；若 Qt `CompositionClient` 预算小于后端/
  Provider 预算，前端会在后端仍可完成时提前中止。
- **当前兜底**：请求期间显示等待状态；失败或超时时保留最后有效页面；不盲目重试。
- **后续建议**：同时观察平均、中位数、最慢样本和阶段耗时；使 Qt 预算严格大于后端
  `/compose` 预算，后者再覆盖 Provider 预算与本地处理余量；超时后返回可区分状态。

### EVAL-04：统一模型输出字段和布局属性错误

首轮真实测评定位到以下格式问题。后端校验与 Qt 页面保护按合同工作，保留原始输出和样本级证据。

| 样本与 Prompt | 实际模型输出 | 处置与结果 | 后续修正方向 |
|---|---|---|---|
| PIC-028 / PB-028「添加两个互相独立的计算器」 | 根节点用 `kind=existing`、`type=Column`、`id=root`，并附带 children | Parser 拦截，HTTP 422 `invalid_layout_plan`；明确类失败 | Prompt 强化 Row/Column 节点使用 `kind=layout`、无 id，`existing` 仅引用当前注册业务叶 |
| PIC-038 / PB-038「把笔记移到最上方，其余保持可访问」 | `decision=allow`，`intentKind="allow/layout"` | 元数据拦截，HTTP 422 `intent_uncertain`；明确类失败 | 使用独立字段的封闭 JSON 示例，避免将决策与类别拼接为同一枚举值 |
| PIC-123「计算器跟其他几个组个工作区 怎么舒服怎么来」 | Row/Column 输出 `gap=16`，值超出封闭枚举 | Parser 首次失败，备用计划还原起始合法空 Column，Qt 渲染成功；按模糊 oracle 通过 | Prompt 明确 gap 仅接受 none/small/medium/large 枚举；持续单独统计备用率 |

本轮明确类失败 2/60，模糊类原模型 DSL 失败 1/25，三条均在后端校验阶段得到安全处置。
修正方向集中于模型 Prompt 对封闭枚举、节点种类和属性取值的说明。真实报告保留测试时的原始合同与结果，
Prompt 修正、空布局备用边界与完整复验已列入 [`improve-provider-output-reliability`](../openspec/changes/improve-provider-output-reliability/)。

## 按设计工作的拒绝和未发现回归

历史 50 样本基线中，9 份被拒绝 LayoutPlan 停在 Parser/Compiler 前后的受控边界。当前 55 个预期拒绝均在意图阶段结束，57 个 HTTP 422 全部保留 Qt 页面。不应通过
近似 Row/Column、添加未知组件、放宽 Schema 或跳过 Validator 来提高表面成功数。

本轮在以下范围未确认产品失败：Surface 导入/规范化导出/恢复默认、Renderer 暂存与
原子提交、固定 seed 合法 DSL 批量渲染、主要业务控件几何与滚动可达性、三档缩放以及
单窗口 XWayland/xcb 生命周期。

## 统一失败保护策略

1. Provider、Parser、Compiler、服务端 Validator 或 Qt Validator 任一失败，无效结果不提交。
2. Renderer 先完成校验和暂存，只在目标可提交时更换活动树；失败保留最后有效页面与
   已复用 QWidget 状态。
3. 慢请求显示明确状态；客户端不盲目重试可能仍在后端执行的请求。
4. 用户始终可导出当前 Surface、导入已知合法 DSL 或恢复受控默认排版。
5. 新的确定性缺陷保存最小 Prompt 或 DSL、错误阶段和无敏感信息的诊断，再加入固定回归。

## 后续优化方向

### 当前数据集覆盖

测试输入来自仓库中版本化的脚本或 JSON，不由 Provider 在运行时改写目标和判定规则。各类数据
分别用于下列验证：

- **七场景意图验收**：[`scripts/run_llm_acceptance.py`](../scripts/run_llm_acceptance.py) 固定 Prompt、
  起始 Surface 和预期结构/错误码，直接断言左右、上下、侧栏、2×2、2:1 权重、重复 Calculator、
  稳定 ID 与越界拒绝；它是当前最强的 Provider 意图证据，但场景数量有限。
- **50 样本 Provider 基线**：
  [`provider-baseline-v1.json`](../shared/evaluation/provider-baseline-v1.json) 用稳定 `PB-xxx` ID 覆盖
  8 类受支持 Prompt（每类 5 条）和 10 条越界 Prompt，记录原文、第一失败阶段、错误码、最终 Surface
  合法性和耗时；多数受支持样本没有完整的逐条意图断言。
- **统一模型固定回归**：[composition-regressions-v2.json](../shared/evaluation/composition-regressions-v2.json) 迁移 v1 的确定性模拟响应，覆盖允许、拒绝和不确定语义、能力类别及表达形态，使用实际 HTTP 合同重放模拟模型响应。`PB-048` 保留原始 Prompt 并检查统一 LLM 1 次、下游零调用。
- **五类意图固定语料**：140 条真实 Prompt，按[统一调用启用门槛](#统一调用启用门槛)统计五类 oracle、模型输出、备用计划和 Qt 提交。
- **历史能力边界语料**：`provider-regressions-v2.json`、`provider-regressions-v2-candidates.json` 和 v1 文件保留当时的 Guard 审计语义与证据。当前回归由统一 runner 执行，`run_capability_regression.py` 兼容入口也调用统一链路。
- **固定 seed SurfaceSpec**：[`generate_legal_surfaces.py`](../scripts/generate_legal_surfaces.py) 以 seed
  `20260821` 生成 25 份合法 DSL，覆盖 Row/Column、五种业务类型、枚举属性、重复/空容器、根叶、
  32 节点和 8 层深度。它证明确定性合同可校验、导入和批量渲染，不证明自然语言生成稳定性。
- **合同 Fixture**：[`shared/fixtures/`](../shared/fixtures/) 固定合法 LayoutPlan、合法 SurfaceSpec 和
  至少 11 类非法 SurfaceSpec，供 Parser、Compiler、Python/Qt Validator 和 Renderer 重复验证。

因此必须分别判断合同合法性、Catalog 能力边界、业务意图、稳定身份、提交/回退和性能；“得到合法
JSON”不能替代其他结论。语料、Fixture、预期结果或生成规则改变时，应提升 `corpusVersion` 或建立
新版本，不能覆盖已用于审计的语义。

### 主要不足

- 50 样本历史基线对组件顺序、嵌套、权重、增删和稳定 ID 的意图断言不足；统一语料覆盖部分已知表达，复杂同义句和关闭能力漏报仍须真实评测。
- Prompt 以中文短句为主，缺少噪声、歧义、冲突约束、中英混合、多语言、注入、伪造 Catalog、
  脚本/URL/样式诱导等 Provider 层反例。
- 状态迁移未系统覆盖“成功→失败→恢复→再成功”、重复组件多次增删和不同前置 Surface；节点数、
  深度、weight 0/10、64 KiB 等边界也未形成合法/非法成对追踪。
- temperature 0 下每条只采样一次，无法估计概率稳定性或把网络波动与模型推理波动分离。
- 尚无代表性真实存量 QWidget 数据；生命周期、ABI、第三方依赖和 Service/API 权限仍未认证。
- 视觉质量主要依靠代表性截图和人工观察，尚无对不可读尺寸、极端比例、溢出和留白失衡的可执行判定。

这些缺口限制结论范围，但不会把当前已经通过的确定性合同测试改写为失败，也不能用样本总数包装成
覆盖率或产品通过率。

### 后续数据集设计

优先扩充能回归已知风险的最小集合，再由新业务和失败证据决定是否引入系统化追踪或门禁：

1. 为 50 样本中的支持意图补齐结构、顺序、权重、增删和稳定 ID 断言；保存
   [`PR-001/PB-048`](../shared/evaluation/provider-regressions-v1.json) 等最小缺陷回归。
2. 为 Parser、Compiler、Python Validator、Qt Validator 和 Renderer 成对增加字段、图不变量及
   上下边界 Fixture；补充成功/失败/恢复状态迁移，验证失败后仍可继续提交。
3. 在固定语料版本上加入同义变形、噪声、歧义、多语言与安全反例；对 Provider 重复采样并报告
   意图满足、受控拒绝、非法输出、语义 no-op、响应时间分位数和失败阶段。
4. 选择少量代表性旧 QWidget，记录 GUI 线程、parent/reparent、QObject ownership、状态/焦点、
   尺寸、ABI、依赖和业务权限前提；针对真实缺陷建立组件兼容回归，而非预设完整分层框架。
5. 为标准窗口和缩放组合保存几何测量与最小可执行视觉阈值；只有持续缺陷证明必要时，再扩展布局
   元数据或质量判定。

当核心支持意图已有语义断言、已知缺陷已有回归、安全边界已有反例后，再考虑需求—风险—用例追踪
与 CI 门禁。本次统一 runner 保留历史语料及旧审计记录，首轮真实 Provider 重放完成，固定分母 140、通过 138。

## 复现命令和证据限制

不调用 Provider 的本地回归：

```bash
pwsh ./tools/build-matrix.ps1
python3 -m unittest discover -s backend/tests/unit -v
python3 -m unittest discover -s backend/tests/integration -v
python3 scripts/run_composition_regression.py --source-sample PB-048
python3 scripts/run_composition_regression.py --output /tmp/composition-regression-v2-results.json
python3 scripts/generate_legal_surfaces.py --seed 20260821 --output /tmp/legal-surfaces.json
python3 scripts/run_surface_import_batch.py --seed 20260821
scripts/run_ubuntu_regression.sh build-gcc-9.3.0
tests/runtime/test_start_ubuntu_demo.sh
tests/runtime/test_runtime_lifecycle.sh
```

单窗口缩放冒烟使用与构建配套的 Qt 5.12.8 runtime root，执行 `scripts/run_ui_smoke.sh <build-dir> <runtime-root> <output-dir>`。本轮在 GCC 9.3.0 工具链容器内使用 `build-composition-9.3.0` 与 `/opt/Qt/5.12.8/gcc_64` 复跑。

五类意图真实验收自动读取现有 `config/provider.local.env`，需要明确的 140 次请求预算。
先完成离线门槛；下列命令使用 GCC 9.3.0 容器中的 Qt 批量入口，以本地回环重放同一批 HTTP 响应。

```bash
qt_replay_command="docker run --rm -v '$PWD:/workspace' -v /tmp:/tmp \
  -e A2UI_REPLAY_INPUT -e A2UI_REPLAY_OUTPUT a2ui-qt-toolchain:gcc-9.3.0 \
  /workspace/build-composition-9.3.0/tests/a2ui_test_surface_batch_rendering replayHttpResults"

python3 scripts/run_composition_regression.py \
  --corpus shared/evaluation/provider-intent-coverage-v1.json \
  --qt-replay-command "$qt_replay_command" --output /tmp/intent-offline.json
```

下一轮确认预算后直接执行，Provider 配置从本地文件读取。

```bash
python3 scripts/run_composition_regression.py \
  --corpus shared/evaluation/provider-intent-coverage-v1.json \
  --qt-replay-command "$qt_replay_command" --real --confirm-real-provider \
  --max-real-requests 140 --output "/tmp/provider-intent-real-$(date +%s).json"
```

历史七场景与 50 样本入口如下。

```bash
scripts/run_provider_acceptance.sh

python3 scripts/run_provider_baseline.py --confirm-50-requests
```

长期保留的证据与语料：

- 七场景审计：[`llm-acceptance-results.json`](llm-acceptance-results.json)。
- 50 样本审计：[`provider-baseline-results.json`](provider-baseline-results.json)。
- 单样本派生证据：[`evaluation-data/`](evaluation-data/README.md)。
- Provider 语料和回归：[`../shared/evaluation/`](../shared/evaluation/)。
- SurfaceSpec/LayoutPlan 合同 Fixture：[`../shared/fixtures/`](../shared/fixtures/)。

两份审计 JSON 均记录 `apiKeyRecorded=false`，不包含可用密钥。Provider 输出具有概率性，新一次
运行必须重新满足断言，不能用旧结果代替实际调用。`/tmp` 中的构建、日志和截图是临时证据，
重启或清理后不可依赖。需要正式留档时，应在仓库外审计位置记录源码版本、工具链、命令、
时间和输出位置。
