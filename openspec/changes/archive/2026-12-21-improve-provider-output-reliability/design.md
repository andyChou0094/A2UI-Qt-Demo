## Context

本 change 承接已归档 `expand-provider-intent-coverage` 的 5.3 修正与复验任务。基线证据为 [首轮 140 条真实 Provider 报告](../../../../docs/provider-intent-coverage-v1-real-results.json)（run ID `intent-real-20261218T144230Z`）以及[评测报告](../../../../docs/verification-and-evaluation.md)。五类意图 oracle 总通过率 138/140，允许布局样本的原模型计划合法率 82/85，Qt 成功候选渲染 83/83，预期拒绝 55/55 且下游零调用。

| 样本 | 实测 | 修正职责 |
|---|---|---|
| PIC-028 | 模型以 existing 引用 Column 容器，携带 children，Parser 拒绝 | 统一 Prompt 的节点职责与例子 |
| PIC-038 | 模型返回 `intentKind="allow/layout"`，元数据门控拒绝 | 独立意图字段和确切取值 |
| PIC-123 | 模型返回数值 `gap=16`，备用恢复空 Column，原模糊 oracle 通过 | 属性枚举指引、空业务布局备用边界 |

首轮未观察到 Compiler 和 Qt Renderer 的确定性渲染错误。三条真实原始响应将作为故障注入证据重放。修正后的 Prompt 有全局影响，需完整真实复验。

## Goals / Non-Goals

**Goals**

- 减少已观察的模型字段、节点种类及属性枚举错误，继续使用现有封闭合同。
- 空业务起始 Surface 遇到模糊非法原计划时明确表达当前请求失败并保留页面，非空合法业务布局的备用仍可用。
- 使用当前 DeepSeek 推荐 API 模型名，记录可核查的实际模型身份及调用参数。
- 修正后真实结果按原冻结语料与 oracle 对比，另外核查 PIC-123 的目标具有实际业务组件。

**Non-Goals**

- 扩展 LayoutPlan/SurfaceSpec DSL、Catalog、业务能力、外部工具或自动重复模型调用。
- 新增独立分类器、全量规则分类器、通用模型修复框架、模型微调或第三方 SDK。
- 推测 Provider 内部 checkpoint 或通过变更题目、oracle 与历史报告获得通过。

## Decisions

### 1. Prompt 合同显式化

在现有 `build_constrained_messages` 中完善结构化说明，沿用 Schema 和白名单。将五类意图的允许/拒绝组合用独立 JSON 字段展示，`intentKind` 仅列出五个枚举值，避免 `allow/layout` 这种可误抄的组合写法。使用一个真实存在的业务 ID 示例与一个空 Column 新增两个 Calculator 示例，覆盖 layout、existing、new 的必需字段与禁止字段。说明 Layout 容器没有稳定业务 ID，子节点类型只能是现有 Row/Column 容器或合法业务节点；业务叶的 existing ID/type 必须匹配 current Surface。

属性枚举以 `shared/schema/layout-plan-v0.schema.json` 和现行验证器为准，明确 gap: none/small/medium/large，align: start/center/end/stretch，justify: start/center/end/spaceBetween/spaceAround/spaceEvenly，weight 为 0–10 的整数并遵循根节点和 justify 约束。模型应保留用户明确要求的注册组件，即使其具体位置或比例模糊，也尽量给出合理合法布局。

三个历史失败响应按原样作为离线故障注入；Parser、Compiler、元数据门控的封闭性与风险优先级保持严格。自动修正任意非法字段会扩大可执行解释范围，当前采用直接提示和现有可靠的失败路径。

### 2. 备用布局边界与 UI 提示

备用只基于经 Validator 验证的 current Surface。当 `allow/ambiguous_layout` 原计划失败且当前存在业务叶时，继续从 current Surface 重建既有受控 LayoutPlan，经过同样 Parser/Compiler/Validator，返回现行 `ambiguous_layout_fallback`。

当 current Surface 没有任何业务叶（包括嵌套空容器）时，备用复制无法提供业务工作区，因此保留原失败阶段和既有错误码，HTTP 422 返回明确重试引导。请求级审计记录 `fallbackSkipReason=empty_current_surface`；没有实际备用计划尝试时 `fallbackAttempted=false`，备用调用数也为 0。不借用非法模型输出添加新业务组件。HostShell 通过现行结构化错误与中文诊断告知本次尚未生成布局、可指定已注册业务组件与方向。合法原计划主动请求空布局仍按既有合同正常提交。

该设计将 PIC-123 的历史安全空布局成功与后续可用编排证据区分开，避免维持空工作区被误解为实现请求。保持首轮冻结 oracle 口径；完整复验增加对三个问题的独立追踪，其中 PIC-123 必须由原模型合规计划生成包含 Calculator 的目标，才能认定该问题得到修正。

### 3. DeepSeek 模型配置与运行身份

2026-12-21 查阅官方 [更新日志](https://api-docs.deepseek.com/updates/) 与 [模型列表](https://api-docs.deepseek.com/quick_start/pricing/)，2026-12-14 发布的 DeepSeek V4.1 Flash 1214 使用 `deepseek-flash` 作为推荐 API 模型名；原 `deepseek-v4-flash` 已兼容路由至最新 Flash 版本。迁移为推荐名称可避免未来旧别名失效，但首轮 2026-12-18 请求了旧别名，实际 checkpoint 缺少回包记录，无法证明这次更名发生了模型升级。

在现有配置文件中将 `A2UI_LLM_MODEL` 改为 `deepseek-flash`，同时更新无密钥示例配置。保持本机 endpoint、密钥、超时及文件权限，其他 Provider 和临时环境变量覆盖机制继续生效。现行 Chat Completions `response_format=json_object` 仍受支持。来源见[Chat Completions 合同](https://api-docs.deepseek.com/api/create-chat-completion/)。

复验沿用现有模式设置，即请求 temperature=0、未显式设置 thinking/reasoning_effort。根据官方[Thinking Mode 说明](https://api-docs.deepseek.com/guides/thinking_mode/)，默认启用思考模式，默认推理强度为 high，此模式中的 temperature 参数没有实际采样控制作用。报告应区分已发送参数和 Provider 文档所述默认行为，不把温度 0 表述为输出确定性保证。本轮先保留模式，避免额外模式切换影响对 Prompt 的归因；记录响应中的 model（若有）及实际请求参数，未知信息为 null 或未提供。无需引入额外认证、API 地址迁移或 SDK。

### 4. 分阶段验证与独立审计

先用冻结语料及真实首轮回包离线验证现行错误合同，完成 Prompt、备用、Qt 提示及模型配置的相关定向回归、Backend 全量、两套 GCC 完整 CTest、源码策略和 OpenSpec 校验。对原始三个失败 response 的注入用于验证确定性安全处置；它不能证明新 Prompt 已影响真实模型。

在确认至少 140 次额外真实请求预算后，以当前 Prompt 与推荐模型名串行完整重放原语料，实际 HTTP 结果逐条重放 Qt。重放对应新运行 ID，保留原审计和配置摘要，比较 138/140、58/60 明确布局、82/85 原模型合法、25/25 模糊可渲染与 1/25 备用的基线。报告类别匹配偏差、原模型合法率、按类通过率、非空备用、空备用跳过、明确 no-op、真实安全拒绝与 Qt 提交/状态、LLM/Parser/Compiler/Renderer 调用与延迟。在完整语料上以五类 oracle 全通过且三条问题都获得原模型合规结果为修正目标；未达目标时保留失败证据和未完成状态，新的运行不得覆盖历史运行。

本轮验收决定（2026-12-21）：完整真实复验按冻结 oracle 记录 138/140，三个针对性问题均得到合法原模型目标，两个分类差异的实际业务布局均满足要求。用户确认接受本轮变更并归档，原自动评测结果独立保留。分类边界、数据集和后续真实复验纳入[后续扩展方向](../../../../docs/evolution-and-scaling-plan.md#三意图与布局语义的评测闭环)。

## Risks / Trade-offs

- Prompt 表述优化可能影响正常分类和输出 → 全量固定语料复验，独立查看 55 个拒绝样本和三条针对性问题。
- 旧别名已转接新模型，无法隔离纯版本的历史效果 → 记录实际请求模型和返回标识，将首次复验的变化归因限制在可核查配置与 Prompt 差异。
- 空业务布局安全失败会降低模糊类可渲染结果中的某些历史成功样本 → 依据冻结 oracle 如实统计，由原模型输出合规业务目标消除问题。
- Provider 的真实采样存在波动和长尾耗时 → 串行执行、记录实际参数与耗时；额外请求预算不足时保留未执行状态。

## Migration Plan

1. 保存原审计及三个原始失败回包，添加定向离线回归断言。
2. 完善统一 Prompt，修正空业务布局的备用处理与中文提示，保持现行安全校验。
3. 通过本地 Provider 配置迁移推荐模型别名，并完善审计信息。
4. 执行全量离线门禁，然后在单独授权预算内运行 140 条真实复验、汇总差异并更新项目文档。
5. 如新版本产生回归，可回退本 change 的 Prompt 与备用行为、模型配置字段，保留新旧审计记录。
