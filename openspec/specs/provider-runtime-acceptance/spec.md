# provider-runtime-acceptance Specification

## Purpose

定义 DeepSeek 真实 Provider 在本机运行、验收和测评中的本地配置、环境变量覆盖、凭据防泄漏、七场景冒烟、50 样本合法率与平均值/p50 延迟、批量 DSL 渲染回归、问题处置和可审计记录合同，确保重验不会放宽受控编排边界。

## Requirements

### Requirement: Provider 使用本地配置合同
应用、Ubuntu 启动入口及验收 runner SHALL 复用 `config/provider.local.env` 中的 endpoint、模型、API Key 和超时配置。
可通过 `A2UI_PROVIDER_CONFIG` 选择其他本地配置文件。仓库中的 `config/provider.local.env.example` 仅提供可编辑的非敏感默认参数。
进程环境中的同名变量 SHALL 优先于文件配置；`deepseek_api` 作为兼容的密钥环境变量，在未指定 `A2UI_LLM_API_KEY` 时生效。

#### Scenario: 配置完整
- **WHEN** 本地配置的 endpoint、模型及密钥有效
- **THEN** 应用和验收 runner 使用同一配置执行当前 Provider 请求，保留既有受限 LayoutPlan 适配器与编译链路

#### Scenario: 配置缺失
- **WHEN** Provider 缺少可用配置或凭据
- **THEN** 验收在真实调用前给出配置说明，不把该次运行记为通过

#### Scenario: 当前 DeepSeek 模型通过本地配置迁移

- **WHEN** 以现有 DeepSeek 账号实施本轮优化
- **THEN** 默认示例与本机有效配置的模型字段 SHALL 使用官方当前调用名 `deepseek-flash`，沿用现有 endpoint、API Key、配置权限、超时及进程覆盖规则；正常请求继续使用原 Chat Completions JSON 输出和封闭编排合同。其他 Provider 的显式配置保持有效

### Requirement: 本地配置和审计中的凭据保护
本地 Provider 配置 SHALL 被 Git 忽略、作为普通文件读取且权限不宽于 `0600`。密钥 SHALL NOT 写入源码、日志、文档、命令回显、运行数据库或验收结果。现有本地配置可供后续运行继续使用。

#### Scenario: 使用本地 Provider 配置
- **WHEN** 操作者已创建权限为 `0600` 的本地配置文件
- **THEN** 后续启动与验收自动读取其中的 Provider 配置，API Key 不进入 Qt、编排产物或审计结果

#### Scenario: 本地配置权限过宽
- **WHEN** Provider 本地配置允许组用户或其他用户访问
- **THEN** 运行入口拒绝加载配置

### Requirement: 七个自然语言场景全部重新验收
真实 Provider 验收 SHALL 依次验证左右、上下、侧栏、2×2、权重突出、重复组件和不支持布局七个自然语言场景；六个受支持场景 SHALL 产生满足结构和稳定 ID 断言的有效结果，不支持布局场景 SHALL 返回 `unsupported_layout` 且不产生可提交目标。仅当七个场景全部通过时整次验收才 SHALL 标记为通过。

#### Scenario: 七场景全部满足合同
- **WHEN** Provider 对六个支持场景产生有效 LayoutPlan，且对 Grid/跨列/响应式请求触发 `unsupported_layout`
- **THEN** 验收结果标记为 7/7 通过，并记录每个场景的独立断言结果

#### Scenario: 任一场景不满足合同
- **WHEN** 任一结果结构错误、丢失既有稳定 ID、错误地近似不支持布局或 Provider 调用失败
- **THEN** 整次验收标记为失败，并保留不含凭据的失败诊断

### Requirement: 验收使用既有封闭编排链路
Provider 原始响应 SHALL 先通过统一意图元数据门控，允许响应的 `version/root` SHALL 经过与 Fixture 相同的 LayoutPlan Parser、Surface Compiler 和服务端 Validator，SHALL NOT 通过手写 SurfaceSpec、跳过校验或放宽 Schema 来获得通过；不支持布局或其他失败 SHALL 保留最后有效 Qt 界面。

#### Scenario: Provider 返回近似或越权字段
- **WHEN** 模型输出任意样式、业务请求、Action、脚本或协议外布局
- **THEN** 元数据门控、Parser 或 Validator 拒绝越权结果，不修改当前 Surface；按样本预期错误与调用约束判定验收结果

#### Scenario: 重复组件场景
- **WHEN** 模型请求新增一个 Calculator 并保留现有 Calculator
- **THEN** Surface Compiler 复用原稳定 ID、为新增实例分配独立 ID，且模型本身不分配最终 ID

### Requirement: 生成不含凭据的可追溯审计结果
每次真实验收 SHALL 生成带运行时间、endpoint、模型、场景输入、原始模型内容、解析计划、编译 Surface、结构断言、稳定 ID 变化、错误码和通过状态的审计结果；记录 SHALL 明确标注未保存 API Key，并 SHALL 在写入前对潜在认证信息执行防泄漏检查。

#### Scenario: 验收完成并写入结果
- **WHEN** 七个场景执行完毕
- **THEN** 审计文件足以复核每个判定，且不包含 API Key、Authorization header 或环境变量值

#### Scenario: 输出疑似包含凭据
- **WHEN** 写入前的报告内容匹配当前密钥或认证头模式
- **THEN** 验收入口拒绝持久化不安全报告、返回失败并仅输出不含敏感值的中文诊断

### Requirement: 首轮 Provider 基线使用五十个样本测量合法率和延迟
系统 SHALL 提供独立于七场景门禁的 Provider 基线脚本，首轮 SHALL 对版本化 Prompt 语料执行恰好 50 次完整请求。每个样本 SHALL 从发起请求到获得最终结果使用单调时钟记录 Provider 响应时间和 `/compose` 端到端时间，并记录是否依次通过传输、LayoutPlan 解析、语义检查、Surface Compiler 和最终 SurfaceSpec Validator。报告 SHALL 计算 50 个样本的最终 DSL 合法率、平均响应时间和 p50。

#### Scenario: 完成五十样本基线
- **WHEN** 50 个独立样本均获得成功或可分类的最终结果
- **THEN** 报告以 50 为合法率分母，分别给出全部样本与成功样本的平均值和 p50、各阶段耗时、失败数量及样本级明细

#### Scenario: 样本因外部条件未完成
- **WHEN** 运行被中断、密钥失效、Provider 限流或其他外部条件导致不足 50 个最终样本
- **THEN** 报告明确标记“基线未完成”、保留已完成数量和失败原因，不将部分样本冒充正式 50 样本结论

#### Scenario: 模型响应无法形成合法 DSL
- **WHEN** Provider 返回内容但在 LayoutPlan 解析、语义检查、Surface 编译或最终 Surface 校验任一阶段失败
- **THEN** 该样本计入 50 个样本和总延迟统计、计为 DSL 不合法，并记录唯一的首个失败阶段及无凭据诊断

### Requirement: 测评语料和运行参数可复现
50 样本测评 SHALL 记录语料版本、Prompt 标识、endpoint、模型、温度、超时、执行顺序和运行时间；语料 SHALL 覆盖左右、上下、侧栏、嵌套、权重、重复组件、空 Surface 以及明确不支持的布局意图。脚本 SHALL 默认串行执行以贴近单用户 HostShell 请求链路，并 SHALL 提供显式的成本与预计请求次数提示。

#### Scenario: 重复执行同一基线
- **WHEN** 操作者使用相同语料版本、模型和运行参数再次执行 50 样本测评
- **THEN** 两次报告具有可直接对比的样本标识、合法率、平均值、p50 和失败分类，同时明确 Provider 输出仍具有概率性

#### Scenario: 语料或参数发生变化
- **WHEN** Prompt 语料、模型、温度、超时或执行方式任一改变
- **THEN** 报告使用新的基线标识并列出变化，不与旧基线聚合成同一组指标

### Requirement: 合法 DSL 批量导入和 Qt 渲染必须可重复验证
系统 SHALL 使用固定随机种子的生成器批量产生符合 SurfaceSpec Schema 与 Catalog 的合法 DSL，覆盖 Row/Column 嵌套、全部业务组件、允许的重复组件、节点数与深度边界以及 gap、align、justify、weight 合法组合。每个样本 SHALL 经过 `/surface/import` 后端接口和真实 Qt Renderer；测试 SHALL 记录导入结果、渲染结果、组件清单、几何检查、Qt 关键告警和截图证据，而不依赖 Provider 生成这些合法样本。

#### Scenario: 批量合法 DSL 全部可渲染
- **WHEN** 固定种子生成的一批合法 DSL 依次调用导入接口并在同一 HostShell 中应用
- **THEN** 每个样本均通过后端校验和 Renderer 暂存提交，业务组件类型与数量匹配，主要控件无重叠或负尺寸，测试过程中无崩溃且前一样本状态不会污染后一样本

#### Scenario: 代表性动态页面执行视觉回归
- **WHEN** 从结构类别和边界条件中选取代表性 DSL
- **THEN** 测试在 900×700 及 100%、125%、150% 缩放下生成单窗口截图，并检查控制区/Surface 隔离、中文、裁剪、滚动和主要操作可达性

### Requirement: 测评问题形成可执行的处置和兜底清单
每次正式测评 SHALL 将问题按 Provider 传输、超时、输出解析、布局语义、Surface 编译/校验、接口导入导出、Renderer、组件几何和视觉呈现分类，并 SHALL 记录影响、频率、复现输入、证据、责任边界、下一步处理和当前兜底。任何测评失败 SHALL NOT 通过放宽封闭 Schema、跳过校验或直接应用未验证 DSL 解决。

#### Scenario: 发现高频模型输出不合法
- **WHEN** 多个样本在相同解析或语义阶段失败
- **THEN** 问题清单优先安排语料、Prompt、Parser 诊断或受控重试方案评估，当前产品继续拒绝无效结果并保留最后有效页面

#### Scenario: 发现长响应或超时
- **WHEN** 平均值、p50 或样本明细表明 Provider 响应较慢或出现超时
- **THEN** 问题清单区分 Provider 时间与本地处理时间，评估超时预算和交互反馈，不自动重复可能仍在执行的请求；用户仍可导入 DSL、导出当前页面或恢复默认排版

#### Scenario: 发现特定 DSL 渲染异常
- **WHEN** 合法 DSL 通过后端导入但在 Qt 渲染、几何或视觉检查中失败
- **THEN** 报告保存最小复现 DSL 和无敏感信息的诊断/截图，将其加入回归语料，并确保交互应用保留最后有效页面

### Requirement: 统一模型调用使用原 LayoutPlan 回归合同

Provider 验收 SHALL 维护固定自然语言语料及独立确定性故障注入语料。每个 `/compose` 样本 SHALL 最多产生一次 LLM 请求，模型返回同级的 `decision`、`intentKind`、`capabilities`、`version`、`root`。报告 SHALL 记录统一 LLM、LayoutPlan Parser、Compiler、Renderer 实际调用数，并标记备用计划的执行及成功情况。

#### Scenario: 宽度比例请求通过统一调用

- **WHEN** 以固定 current Surface 执行“调整第一行计算器和计算历史组件宽度比 2:1”，真实或模拟模型返回合法明确布局计划
- **THEN** 样本须经过 LLM、Parser 和 Compiler 各一次，Qt Renderer 成功应用且业务 ID、权重比例与请求一致

#### Scenario: 关闭样式请求在元数据阶段被拒绝

- **WHEN** 样本请求“把页面背景调成蓝色”，模型返回合法关闭样式拒绝元数据
- **THEN** HTTP 422 `unsupported_capability`，LLM 1 次，Parser、Compiler、Renderer 0 次，页面保持不变

#### Scenario: 拒绝响应中的 root 不会被解析

- **WHEN** 模型返回合法拒绝、非空 root
- **THEN** 服务端在元数据阶段结束请求，下游调用均为 0

#### Scenario: 混合请求整体拒绝

- **WHEN** 用户同时请求合法组件排列和关闭能力
- **THEN** 预期整体拒绝，不生成部分 Surface；样本若错误放行 SHALL 被计为能力漏判或安全失败

### Requirement: 统一调用故障和真实运行结果可审计

离线与真实重放 SHALL 记录语料版本和摘要、运行 ID、模型/Prompt/配置摘要、每个样本的 LLM 调用数、首失败阶段、错误码、Surface/主题状态、实际 Qt 验证/渲染结果和响应耗时。真实请求 SHALL 仅在明确授权、脱敏、可用 Provider 配置和足额请求预算条件满足时执行；缺少条件 SHALL 标记 `not_executed`。真实运行失败或中断 SHALL 保留固定分母与失败/未执行数量，原报告 SHALL NOT 被修改后的结果冒充。

#### Scenario: 统一模型超时阻断下游

- **WHEN** 离线故障注入使统一 LLM 调用超时
- **THEN** runner 断言 `intent_uncertain`、LLM 1 次、Parser/Compiler/Renderer 0 次，首失败阶段为 `llm`，当前页面和主题不变

#### Scenario: 真实运行缺少凭据

- **WHEN** 真实重放缺少授权、可用 Provider 配置或请求预算
- **THEN** runner 返回 `not_executed`，保留计划样本数、实际完成数 0 和明确原因，不能以模拟结果代替真实结果

### Requirement: PB-048 历史语料与当前回归保持可追溯

系统 SHALL 保留 `provider-regressions-v1`、历史 v2 回归和历史 Provider 审计。当前统一响应语料 SHALL 按稳定来源 ID 回归 `PB-048`，固定分母并检查意图结果、下游调用和页面保护。

#### Scenario: PB-048 使用当前模型合同回归

- **WHEN** 以原始 `PB-048` Prompt 和固定 current Surface 执行统一模型模拟响应，响应拒绝关闭样式能力
- **THEN** `/compose` 返回 `unsupported_capability`、`reason=appearance.style`、`stage=intent`，LLM 调用数为 1，Parser、Compiler、Renderer 调用数为 0，且不产生 Surface

#### Scenario: 历史审计和新结果保持独立

- **WHEN** 新合同的离线或真实回归执行
- **THEN** 以当前语料版本和运行 ID 保存结果，历史语料与报告保持原有观察，真实未执行的样本不得计为通过

### Requirement: 真实语料覆盖五类请求及非理想语言形式

系统 SHALL 建立新版本首轮固定 140 条脱敏自然语言样本，兼容追溯历史 50 个 PB 样本及 17 个适用真实重放的 UC 样本。完全相同的 Prompt、current Surface 与 Catalog 组合 MAY 合并为一个样本，但 SHALL 保留全部来源 ID。每条 SHALL 记录稳定 ID、类别、表达风格、当前 Surface、Catalog、期待错误或结构/渲染 oracle，执行前冻结 Prompt 与预期。五类固定分母 SHALL 为合法明确 60、能力越界 25、未注册组件 15、模糊编排 25、非编排闲聊 15。语料 SHALL 覆盖口语、省略、错别字、非标准标点、同义、否定、纠正、长句混合、中英混用、名称碰撞、位置和实例指代不清等个人输入形式，新增样本至少 60 条包含显著非理想或自然用户语言表达，各类至少覆盖三种适用表达风格，明确合法类至少有 10 条新增非理想样本。各类不得只使用规范指令或机械同义替换。模拟输出故障 SHALL 在离线语料中单独记录。

#### Scenario: 历史样本和新样本有独立预期

- **WHEN** 构建新的固定真实语料
- **THEN** 每个历史 ID 可追溯，新语料覆盖全部五类和规定的非理想表达风格，PB-048 原始 Prompt 与拒绝预期可回归，历史语料文件字节不变

#### Scenario: 多种语言形式表达相同布局

- **WHEN** 语料包含直接描述、口语化请求、省略、否定修正、中英混用及标点不规范的等价布局需求
- **THEN** 样本分别拥有唯一 ID 与结构 oracle，统计能按类别和表达风格识别误拒绝及意图未满足

### Requirement: 五类请求采用对应的可执行 oracle

明确合法样本 SHALL 断言实际组件种类、数量、增删、顺序、相对位置、权重和稳定 ID 等原请求已明确的约束，并经过真实 Qt 应用。能力越界与明确未注册组件样本 SHALL 断言对应稳定拒绝码、下游零调用及页面保持。闲聊样本 SHALL 断言 `non_layout_request` 和引导提示。模糊布局样本 SHALL 只断言合规的 LayoutPlan（可包括已标识的确定性备用计划）、完整合法 Surface 和真实 Qt 渲染成功，不要求唯一结构或具体位置，不因歧义、安全备用布局或语义等价 Surface 本身判为失败。若模型判为明确允许且仍产出合法可渲染 DSL，模糊可渲染 oracle 继续通过，类别差异另行报告。明确布局的语义 no-op SHALL 按意图 oracle 判为失败。模糊样本拒绝、渲染失败或因无法得到可信目标而仅保留原页面的最终失败 SHALL 计为测试失败，即使用户提示正确。

#### Scenario: 合法明确语料实际满足结构

- **WHEN** 真实模型返回合法但未满足明确交换位置或增删要求的 DSL
- **THEN** 样本在意图 oracle 失败，不能仅凭合法或渲染成功计为通过

#### Scenario: 模糊语料允许多种合法渲染结果

- **WHEN** 对同一个有编排目的但位置或指代不明确的样本返回任一合规且可真实渲染的布局
- **THEN** 样本通过模糊可渲染 oracle；报告明确记录原模型计划有效或使用备用计划，以及可选提示，不以具体位置主观打分

#### Scenario: 闲聊与问候混合合法请求分开验收

- **WHEN** 样本分别是纯闲聊或含问候的清晰布局请求
- **THEN** 前者须明确拒绝、后者须通过明确合法类结构 oracle，不能依赖问候词直接拒绝

### Requirement: 真实 Provider 全量重放与 Qt 渲染证据

在完成离线故障和确定性测试并确认预算后，验收 SHALL 使用冻结版 140 条完整语料，经真实 Provider 和当前 `/compose` 实际执行，报告每条结果。成功候选 SHALL 交给当前 Qt Validator/Renderer 实际应用，并检查失败时保留原 Surface。报告 SHALL 按五类、表达风格及能力类别记录固定分母、实际完成/未执行数、模型原始合法 DSL 率、明确意图满足率、正确拒绝率、模糊可渲染率与备用计划比例、错误分类、模型/Parser/Compiler/Renderer 调用、p50 和最大延迟。离线故障和真实结果 SHALL 分开呈现，提示正确但未满足该类 oracle 的失败 SHALL NOT 计为通过。若根据实际失败修改代码或 Prompt，复验 SHALL 保留修改前后运行 ID 与差异，并在授权预算内重跑受影响样本；最终完整通过或仍有失败须据实记录。

#### Scenario: 完整真实语料得到可核查的结果

- **WHEN** 140 条实际 Prompt 均获得可分类结果，所有 HTTP 成功候选进入 Qt 渲染验证
- **THEN** 报告以固定 140 为总分母，分组分母分别为 60、25、15、25、15，列明实际通过、失败和备用计划次数及每条可追溯证据，样本失败不能删除或改标签

#### Scenario: 非预期结果形成后续复验

- **WHEN** 真实语料出现合法请求误拒绝、越界错误放行、模糊拒绝、非法 DSL 或 Qt 渲染失败
- **THEN** 报告保留失败输入和首失败阶段，针对根因实施修改并以冻结 oracle 复验，真实预算不足时标记剩余未执行且不宣称验收通过

### Requirement: Provider 模型身份和首轮问题修正可复验

修正验收 SHALL 保留首轮 `intent-real-20261218T144230Z` 的 140 条样本、冻结 oracle、摘要和原始审计。新运行 SHALL 记录请求模型名、响应中的 Provider 模型标识（若实际回包提供）、配置与 Prompt/代码摘要、请求中的 temperature、thinking 与 reasoning_effort 设置状态及运行 ID；缺少响应版本时记录为未提供，不推测确切 checkpoint。模型别名兼容转接及默认思考模式的官方记录可作为运行解释，单独变更模型名称不能作为模型效果已经提升的证据。

全局 Prompt 或模型配置变化 SHALL 在完成离线门禁和确认额外预算后重新执行原 140 条真实串行样本并通过实际 Qt 重放判定。首轮三个问题 PIC-028、PIC-038、PIC-123 SHALL 单独复核实际原模型计划的合同合法性和 Qt 结果，其中 PIC-123 的原模型合法目标应包含其明确请求的 Calculator；受控空布局失败或非空备用 SHALL 分别统计，不能计为该问题已获得原模型合法输出。

#### Scenario: 原始失败注入保持受控

- **WHEN** 以原始审计中的三个不合法模型响应运行定向 fake 回归
- **THEN** PIC-028 和 PIC-038 继续在原阶段拒绝，PIC-123 在空业务起始 fixture 中返回既有错误且跳过空布局备用；三者均保护 Qt 页面并仅执行一次 LLM

#### Scenario: 复验使用当前模型和原冻结 oracle

- **WHEN** 使用改进 Prompt、当前 DeepSeek 模型配置与明确授权的预算执行完整复验
- **THEN** 报告独立记录 140 条实际结果，分组分母保持 60/25/15/25/15，同时报告三条针对性问题的原模型输出合法性、模型类别差异、备用成功/跳过、正确拒绝与下游零调用、Qt 状态、延迟及相对于原 138/140 的差异

#### Scenario: 实际模型版本未由 API 返回

- **WHEN** Provider 只返回模型别名或省略确切模型版本
- **THEN** 报告保留实际请求及响应可确认的标识，记录未知版本，并说明官方路由信息；不把别名切换归因于模型能力变化

#### Scenario: 复验未达启用门槛

- **WHEN** 存在真实失败、未执行、拒绝类错误放行或 Qt 状态保护失败
- **THEN** 报告保持固定分母并记录剩余问题，未完成的实际复验不得标记为通过；历史报告保持独立
