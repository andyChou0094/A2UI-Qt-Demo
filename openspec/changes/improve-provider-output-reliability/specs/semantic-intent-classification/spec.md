## ADDED Requirements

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
