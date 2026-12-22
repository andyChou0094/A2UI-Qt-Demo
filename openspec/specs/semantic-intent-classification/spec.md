# semantic-intent-classification Specification

## Purpose

定义一次统一 LLM 调用如何在原有 LayoutPlan 顶层增加 `decision` 和 `capabilities` 元数据。模型不能扩展 Capability Policy 或生成 LayoutPlan 之外的指令；服务端先执行元数据门控，再决定是否调用既有 LayoutPlan Parser。

## Requirements

### Requirement: 原 LayoutPlan 顶层使用封闭意图元数据

统一模型 SHALL 返回同级 `decision`、`intentKind`、`capabilities`、`version` 和 `root` 五个字段。`decision` SHALL 为 `allow` 或 `reject`；`intentKind` SHALL 属于 `layout`、`ambiguous_layout`、`unsupported_capability`、`unknown_component`、`non_layout`；`capabilities` SHALL 是唯一字符串数组，每项来自 Capability Policy。顶层 SHALL NOT 出现额外字段、嵌套 plan、自由文本策略原因、SurfaceSpec 或任意可执行内容。允许响应继续使用既有 `version/root` LayoutPlan DSL，拒绝响应 SHALL 使用 `root={}`；后端始终忽略拒绝响应的 root。

#### Scenario: 合法宽度比例请求保留原 DSL 结构

- **WHEN** 模型收到有效 current Surface 和“调整第一行计算器和计算历史组件宽度比 2:1”
- **THEN** 响应为 `decision=allow`、`intentKind=layout`，能力属于启用能力，既有 LayoutPlan 表达 Row 和 2:1 权重

#### Scenario: 关闭样式能力使用拒绝元数据

- **WHEN** 用户请求“把页面背景调成蓝色”
- **THEN** 响应为 `decision=reject`、`intentKind=unsupported_capability`，`capabilities` 包含 `appearance.style`，模型输出空 root

#### Scenario: 模型越权字段被拒绝

- **WHEN** 模型返回额外字段、未知能力或未知意图类别
- **THEN** 服务端在 LayoutPlan 解析前将响应视为无效，返回 `intent_uncertain`，不执行任何模型额外内容

### Requirement: 后端先校验意图元数据再解析 LayoutPlan

服务端 SHALL 首先校验 `decision`、`intentKind`、`capabilities` 及 Capability Policy。`layout`、`ambiguous_layout` SHALL 与 `allow` 和非空的启用能力数组一致；`unsupported_capability` SHALL 与 `reject` 和至少一项关闭能力一致；`unknown_component` SHALL 与 `reject`、仅启用能力或空能力数组一致；`non_layout` SHALL 与 `reject`、空能力数组一致。任何不一致 SHALL 在 DSL 解析前返回 `intent_uncertain`。只有已验证的允许决策 SHALL 提取 `version/root` 进入 Parser；拒绝 root 不参与判定。

#### Scenario: 拒绝响应中的幻觉 DSL 不会执行

- **WHEN** 模型返回合法拒绝元数据与非空 root
- **THEN** 服务端按已确认的拒绝类别返回错误，Parser、Compiler、Renderer 调用为 0

#### Scenario: 允许决策包含关闭能力时不执行

- **WHEN** 模型返回 `allow` 和至少一项关闭能力，或允许决策使用拒绝类 `intentKind`
- **THEN** 服务端返回 `intent_uncertain`，不解析 root

#### Scenario: 闲聊不被伪装成布局

- **WHEN** 模型确认用户仅询问天气、问好、聊天或询问计算结果等与组件编排无关的内容
- **THEN** 使用 `reject/non_layout`、空 capabilities 和空 root，后端不得编译生成无关布局

### Requirement: 无法验证的统一响应安全回退

统一模型超时、不可用、返回无效 JSON、缺失必需字段或元数据矛盾时 SHALL 返回 `intent_uncertain`、`stage=intent`、`reason=intent.uncertain`、`retryable=true`，Parser、Compiler、Renderer 调用为 0。合法允许元数据所附 `version/root` 存在但非法时，明确布局 SHALL 继续使用既有 LayoutPlan 错误合同，模糊布局 SHALL 进入受控的模糊布局兜底合同。非法模型 root SHALL NOT 进入 Compiler 或 Renderer。

#### Scenario: 统一模型故障保留当前页面

- **WHEN** 一次模型调用超时、完全无法解析或未通过必需元数据校验
- **THEN** `/compose` 返回 `intent_uncertain`，没有目标 Surface，现有页面保持不变，前端显示可执行的中文改写或重试建议

### Requirement: 自然语言请求按编排目的与实际授权处理

模型 SHALL 根据当前 Surface、Effective Catalog、能力策略和用户完整请求区分五类意图。表达不规范、未指定方向、组件位置或实例指代不唯一等 SHALL NOT 成为拒绝已明确具有布局目的请求的理由。此类请求 SHALL 使用 `ambiguous_layout` 并选择合法的已注册组件布局。明确要求新增、显示或修改无法映射到注册组件的实体 SHALL 使用 `unknown_component`。问候、礼貌和无关上下文伴随实际布局指令时 SHALL 以实际布局需求为准。明确关闭操作优先整体拒绝，只有否定了某关闭操作或将其作为组件名称时 SHALL NOT 因词面碰撞拒绝合法请求。

#### Scenario: 模糊位置或指代继续编排

- **WHEN** 用户提出“把那个常用的挪一挪”“历史那个放旁边吧”或在存在多个可选实例时指代不清，而请求具有编排目的且未明确要求越界
- **THEN** 模型 SHALL 返回 `allow/ambiguous_layout` 与有效能力及合法 LayoutPlan，不返回澄清错误或因模糊本身拒绝

#### Scenario: 明确未注册组件与模糊指代区分

- **WHEN** 用户明确要求添加 Catalog 不存在且无法映射的天气卡片或股票组件
- **THEN** 模型 SHALL 返回 `reject/unknown_component`，不得凭空定义组件 type 或用无关已注册组件冒充

#### Scenario: 混合关闭能力优先拒绝

- **WHEN** 用户说“随便排一下计算器，再把背景改蓝”
- **THEN** 模型 SHALL 返回 `reject/unsupported_capability` 并包含关闭样式能力，不能将明确越界部分解释为可忽略的模糊布局

#### Scenario: 问候加真实编排请求按布局处理

- **WHEN** 用户说“你好啊，拜托把计算器放左边，历史放右边”或使用存在错别字但仍能识别的合法布局表达
- **THEN** 模型 SHALL 按请求的编排意图生成允许响应，而非仅因为问候或语言风格拒绝

### Requirement: 统一 Prompt 明确模型输出合同的字段和节点边界

统一 Prompt SHALL 将 `decision` 和 `intentKind` 作为独立 JSON 字段展示各合法值及其对应关系，明确版本与必需字段以及拒绝时的空 root。Prompt SHALL 明确 Row/Column 的 `kind=layout`、无 id 与 children 约束；`kind=existing` SHALL 只引用 current Surface 中已注册的业务叶及其原始 ID/type；`kind=new` SHALL 只使用 Catalog 已注册业务类型。gap、align、justify、weight 的取值与原 LayoutPlan 合同一致。模型输出违反任一合同 SHALL 继续走既有严格校验；请求最多调用模型一次。

#### Scenario: PIC-038 独立意图枚举

- **WHEN** 模型收到“把笔记移到最上方，其余保持可访问”
- **THEN** Prompt 明确示范 `"decision":"allow","intentKind":"layout"`，模型的 `intentKind` 必须是单一枚举；若故障注入返回 `allow/layout`，服务端仍返回 `intent_uncertain`，Parser、Compiler、Renderer 调用均为 0

#### Scenario: PIC-028 空布局中新增两个 Calculator

- **WHEN** 用户从空 Column 请求“添加两个互相独立的计算器”
- **THEN** 合法模型响应须用 layout 容器与两个 new 业务节点表达请求；existing 容器引用或为 new 提供 id 的非法模型计划仍由既有 DSL 校验拒绝

#### Scenario: PIC-123 模糊编排属性取值受控

- **WHEN** 用户请求“计算器跟其他几个组个工作区 怎么舒服怎么来”
- **THEN** Prompt 明确 gap 只能是 `none/small/medium/large`，普通像素数值不能出现在 gap 中；合法输出应包含用户明确命名的注册组件，故障注入的 `gap=16` 仍由 DSL 校验拦截
