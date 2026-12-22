## MODIFIED Requirements

### Requirement: 编排 API 与业务 API 隔离
即使运行在同一个 FastAPI 进程中，编排端点与 SQLite-backed Mock Calculation Business API 及其他已装配业务模块（包括监测）也 SHALL 使用相互独立的模块、Router、客户端及数据访问依赖。Agent Service SHALL 根据已启用组件的有效 Catalog 编排布局，`/compose` SHALL NOT 导入或调用任何具体业务模块数据访问层或处理业务操作。

#### Scenario: 编排链路没有计算记录请求权限
- **WHEN** `/compose` 处理任意 Prompt
- **THEN** 它既不生成也不执行 `/api/calculations*` endpoint、HTTP method 或 request body

#### Scenario: 监测业务操作不由编排执行
- **WHEN** 自然语言要求确认告警、改变监测数据或执行未开放业务 Action
- **THEN** 按既有能力门控拒绝，编排服务不执行监测业务写入或查询数据层

## ADDED Requirements

### Requirement: 编排链路使用同一有效 Catalog
一次 `/compose` 请求 SHALL 使用可信应用装配提供的同一有效 Catalog 定义，供模型识别、LayoutPlan 校验、稳定 ID 编译、SurfaceSpec 校验及受控备用计划共同使用。文档导入、导出和默认校验 SHALL 使用当前有效 Catalog。拒绝未注册类型的引导与实际可用组件相符。

#### Scenario: 单模块环境请求其他模块组件
- **WHEN** 编排服务仅启用监测模块，模型请求创建未启用的计算组件
- **THEN** 该请求按同一有效 Catalog 被模型门控或后续类型校验拒绝，错误引导反映实际可用模块组件
