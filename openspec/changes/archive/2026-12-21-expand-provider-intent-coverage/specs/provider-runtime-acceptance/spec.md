## MODIFIED Requirements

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

## ADDED Requirements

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
