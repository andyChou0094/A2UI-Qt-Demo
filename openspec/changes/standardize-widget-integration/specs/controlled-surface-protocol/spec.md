## MODIFIED Requirements

### Requirement: Catalog 是业务编排能力的唯一依据
系统 SHALL 维护由可信装配的业务模块元数据汇总得到的有效 Catalog，描述每个可编排业务叶子的 type、version、displayName、module、description、multiple、允许的展示参数和布局说明，并 SHALL 拒绝有效 Catalog 未授权的业务类型或字段。模型上下文、LayoutPlan、SurfaceSpec 双端校验与 Schema 的业务类型枚举 SHALL 来源于相同的有效定义；`Row`、`Column` SHALL 作为协议布局节点单独校验，不作为业务 QWidget Catalog 条目。当前部署中未启用模块的类型不属于有效 Catalog，组件类型新增无需修改通用 DSL 结构。

#### Scenario: 拒绝未知业务组件
- **WHEN** LayoutPlan 或 SurfaceSpec 引用了 Catalog 中不存在的业务组件类型
- **THEN** 系统在修改任何活动 QWidget 树之前使校验失败

#### Scenario: 拒绝未启用模块的组件
- **WHEN** 某类型属于已定义但当前未启用的模块，编排结果或导入 Surface 引用了该类型
- **THEN** 有效 Catalog 的类型校验拒绝，Backend 与 Qt 保持一致，原页面不变
