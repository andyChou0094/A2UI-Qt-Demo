## Why

项目已验证受控 AI 编排，但通用编排代码依赖具体 Demo 组件，新增组件还需在 Catalog、Schema、校验器与应用装配多处重复维护。下一阶段应先建立通用低代码工作台的模块化接入和统一布局提交边界，通过不同业务行为的演示组件证明可扩展性，并为用户可见组件市场、手动编辑和异步编排提供基础。

## What Changes

- 按业务模块组织 Qt 组件、Service、注册入口及 Backend Router、业务数据与生命周期，由可信应用装配层显式启用模块，解除通用编排核心对具体业务组件的代码及构建依赖。
- 建立模块级元数据和 Effective Catalog 合同，统一用户可读名称、业务模块、模型语义、类型、版本、多实例及布局提示；生成对应 Schema 类型枚举，前后端使用一致的 Catalog 快照，并验证与可信 Registry 的一致性。
- 明确组件嵌入、所有权、依赖注入、异步业务请求、局部状态、域内联动、资源释放、直接工厂和薄 Adapter 的接入规范。适配现有五类组件及计算业务 API，修复多实例写入结果关联和轮询刷新时的记录选择、草稿保护问题。
- 新增独立的环境监测演示模块，包含 `MonitoringPointList`、`EnvironmentOverview`、`EnvironmentTrend`、`AlarmList`、`AlarmDetail`，通过有界模拟监测数据、定时查询、纯前端选中状态及后端告警确认展示不同联动场景。所有模块与组件均可选。
- 优化通用宿主及 Demo 组件视觉和交互，提供清晰可辨的组件边界、数据新鲜度、操作及异常反馈。由可信布局预设资源提供计算、监测、混合和空白工作台示例，保持单一通用工作台定位。
- 建立 `WorkspaceController`，统一 AI、导入、默认布局及可信预设的 SurfaceSpec 提交、版本管理、诊断和原子渲染入口，不变更现有布局 DSL 或扩大 Agent 业务能力。
- 沉淀开发者接入指南、最小工厂与 Adapter 示例、独立及混合模块装配、组件联动、生命周期和布局提交验收证据。后续组件市场、鼠标拖拽编辑及异步任务展望见[下一步工作清单](../../../../docs/next-development-tasks.md)，另行立项。

## Capabilities

### New Capabilities

- `widget-module-integration`: 模块独立装配与依赖边界、组件元数据及 Registry 一致性、组件接入生命周期和认证合同。
- `workspace-layout-management`: 通用工作台统一 Surface 提交、版本管理及可信布局预设。
- `monitoring-demo-widgets`: 独立可选监测模块、模拟监测数据、前端域内状态联动、后端告警操作与组件独立使用。

### Modified Capabilities

- `controlled-surface-protocol`: 以启用模块汇总的有效 Catalog 为类型和实例约束依据，保留封闭 DSL。
- `agent-surface-composition`: 扩展编排与独立业务模块之间的隔离及同一有效 Catalog 校验合同。
- `reusable-demo-widgets`: 既有组件迁移为可选业务模块，修复写入关联及历史记录选择和草稿保护，保留原业务行为。
- `host-ui-presentation`: 维持通用宿主定位，为新增 Demo 组件提供统一视觉、状态反馈及可信默认布局可配置能力。

## Impact

- Qt：CMake target、`frontend/app/`、`frontend/composition/`、Registry、Catalog、业务模块及 Service、QSS；维持 Qt 5.12.8/C++14 和既有支持工具链。
- Backend：应用装配与生命周期、Catalog、Agent 校验和业务模块；保留 `/compose`、Surface 文档与 `/api/calculations` API，新增监测业务 API 及必要 Catalog 一致性信息。
- Shared：模块元数据、生成的有效 Catalog 与 Schema、布局预设、Fixtures 与演示语料。保持冻结评测语料、历史结果及合法既有组件类型兼容，任何新真实 Provider 评测按独立安排进行。
- 测试及文档：组件接入指南、原组件回归、监测业务及状态联动、模块化构建和配置、有效 Catalog 一致性、Qt 原子提交及视觉可达性验证。
