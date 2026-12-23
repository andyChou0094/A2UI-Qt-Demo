## Why

组件模块化接入与统一工作台提交合同已经完成并归档，目前用户仍主要依赖自然语言编排和手工导入 SurfaceSpec 来选择、组合与调整组件。下一阶段需要让用户无需编写代码、无需配置 Provider 即可浏览和搜索已启用组件、应用可信布局预设，并直接在工作台内拖入组件、重排、移动、删除及构造嵌套布局。组件市场与手动拖拽编辑共用同一次有效 Catalog、同一确定性编译入口和 WorkspaceController 版本保护，合并在同一 Change 中规划可以避免两套布局操作合同在此后并行演进。

## What Changes

- HostShell 增加可折叠的组件市场，基于启动时的有效 Catalog 显示已启用组件的名称、所属模块、用途及实例约束，支持搜索、模块筛选与点击添加。
- 将当前 Surface 与有效 Catalog 联动，显示单实例组件已存在状态；合法空布局可以开始添加任一已授权组件，组件条目提供受控的点击和拖拽来源。
- 提供可信计算工具、环境监测、混合、空白等布局预设的浏览与应用入口，并反馈引用禁用类型或提交失败的原因。
- Backend 增加确定性 LayoutPlan 编译接口，复用当前校验、Catalog、Policy 与 Compiler；点击添加和手动编辑均不调用 LLM，既有业务组件通过 `existing` 保持身份。
- HostShell 增加显式布局编辑模式与拖拽把手：用户可从市场拖入组件、在同一容器内重排、跨容器移动、在目标边缘插入、将目标组件与拖入组件构造为正交嵌套 Row/Column 容器，以及删除业务组件；拖动中显示可用落点和插入方向预览，取消拖拽不修改页面。
- 手动编辑基于当前有效 Surface 构造目标 LayoutPlan，再经确定性编译生成完整候选 SurfaceSpec；拖动和预览不直接修改 Renderer 的活动 QWidget 树，已用组件的 `id/type`、QWidget 身份及业务状态保持。
- 将点击添加、预设应用和手动编辑纳入现有 WorkspaceController 的版本保护与原子提交合同。模型编排请求执行期间禁用手动编辑，手动编辑的编译与提交期间禁用其他布局操作；手动编辑成功后更新当前有效 SurfaceSpec，使后续 AI 编排请求携带的当前布局 DSL、导出和文档操作保持同步，旧结果仍受版本与请求身份保护。暂停/恢复编排期间继续手动编辑属于后续业务功能，不在本轮实现。
- 增加组件市场、预设、手动编辑与确定性编译的契约、交互、失败保护和回归证据，并更新相关文档与任务清单。

## Capabilities

### New Capabilities

- `component-market`: 用户可见的可信组件发现、搜索筛选、点击或拖拽添加及布局预设选择与应用。
- `manual-workspace-layout-editing`: 工作台内受控的拖拽添加、重排、移动、删除、边缘插入与正交嵌套编辑，以及其预览、编译和统一提交行为。

### Modified Capabilities

- `agent-surface-composition`: 确定性 LayoutPlan 编译 HTTP 合同同时服务组件市场点击添加与手动拖拽编辑，共用有效 Catalog、能力策略、Compiler 与双端校验边界。
- `workspace-layout-management`: 将组件市场生成的候选、预设与手动编辑纳入统一当前布局、来源、请求身份及版本管理，明确手动编辑与进行中编排结果的资格关系。

## Impact

- Qt：`frontend/component_registry/`、`frontend/app/`、`frontend/composition/`，补足已加载元数据的只读展示能力、组件市场、宿主维护的拖拽把手与落点预览、受控拖拽交互，以及 WorkspaceController 的手动编辑版本提交入口。
- Backend：`backend/agent_service/`，新增确定性编译 Router/端点及相关合同验证，保留 `/compose` 和 `/surface/*` 的现有调用契约。
- Shared：复用组件模块元数据、Catalog、布局预设和现有 LayoutPlan/SurfaceSpec v0.1，不新增布局类型或 DSL 版本。
- 测试与文档：新增手动编辑、市场、预设、确定性编译、布局操作互斥及当前 DSL 同步合同回归，更新启动指南、技术架构、验证报告及开发任务清单。
- Qt 5.12.8、C++14、双 GCC 工具链及现有业务模块隔离合同继续适用；原生异步编排任务 API 仍按 `async-composition-execution` 独立推进。当前 DSL 不提供任意尺寸字段，组件边缘拖拽缩放不在本 Change 范围，可行性见 design 的对应决定。
