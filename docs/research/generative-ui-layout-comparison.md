# 生成式 UI 布局模型调研

调研时间：2026-08-14。本文保留影响本项目架构选型的外部机制比较，外部资料对应调研时的版本。项目当前能力见[技术架构](../technical-architecture.md)。

## 决策问题

对于存量 Qt 工作台，模型生成能力需要可约束，组件内部业务行为要由本地实现掌控，重排还需保持业务实例身份。以下方案分别提供不同层面的参考。

| 方案 | 核心模式 | 对 Qt 项目的借鉴 |
|---|---|---|
| Google A2UI | Catalog 约束的 Surface 消息、稳定组件 ID、客户端原生渲染 | 声明式组件树和受限几何能力。Qt 自行保证 QWidget 生命周期 |
| Vercel Labs json-render | Catalog schema、Registry、`root/elements` 规格与增量更新 | 封闭类型/属性、平铺树与稳定键、可审计更新 |
| MCP Apps / OpenAI Apps SDK | 关联 tool 的 UI Resource、iframe、消息通信和权限隔离 | 可信宿主、资源与权限边界，适合完整 View 隔离 |
| AG-UI | Agent 与前端的事件、运行状态和 snapshot/JSON Patch | 后续进度、状态同步与传输层参考 |
| Vercel AI SDK UI | 预定义工具参数及 React 组件映射 | 由开发者限定模型可用能力，业务组件掌控实现 |

### A2UI 与 json-render 的布局设计

A2UI 核心协议处理 Surface、组件 ID 与更新消息，Basic Catalog 定义 Row/Column、List、Card 等布局组件。Row/Column 的 `justify/align` 和子项 `weight` 表达相对几何关系。容器类型与属性由 Catalog 决定。自定义 Catalog 可扩展语义，但仍需明确许可范围。[A2UI v0.9 协议](https://a2ui.org/specification/v0.9-a2ui/) · [Basic Catalog Schema](https://github.com/a2ui-project/a2ui/blob/main/specification/v0_9_1/catalogs/basic/catalog.json) · [Renderer Development](https://a2ui.org/guides/renderer-development/)

json-render 通过元素键、规格与 Catalog 将生成约束和实际渲染分离，shadcn Catalog 的 Stack/Grid 提供受限排列、间距等属性。组件 key 与增量编辑适用于多轮更新。[官方仓库](https://github.com/vercel-labs/json-render) · [Specs](https://json-render.dev/docs/specs) · [shadcn API](https://json-render.dev/docs/api/shadcn)

两者都支持稳定的声明式身份，但 QWidget 的 QObject 所有权、reparent、安全工厂与局部状态保护仍需要本地 Renderer 保证。

### 传输、工具与完整 View

MCP Apps 通过 sandboxed iframe、CSP、权限声明和主宿通信交付完整 View。AG-UI 侧重 Agent 运行事件，而 UI 结构语义由具体应用定义。Vercel AI SDK UI 通过开发者预定义工具与 React 组件关联模型行为。这些机制对后续交互与隔离设计有价值，当前 Qt 布局则由本地组件树合同提供。

资料见[MCP Apps](https://github.com/modelcontextprotocol/ext-apps/blob/main/docs/overview.md) · [OpenAI MCP UI](https://developers.openai.com/plugins/build/chatgpt-ui) · [AG-UI Events](https://docs.ag-ui.com/concepts/events) · [Vercel Generative UI](https://ai-sdk.dev/docs/ai-sdk-ui/generative-user-interfaces)

## 项目选择与适用边界

项目吸收 Catalog/Registry、受控语义布局、稳定 ID 和提交前校验机制，采用受限 LayoutPlan 编译成单一完整 SurfaceSpec。Row/Column、枚举间距、对齐、分布和相对权重满足初始业务工作台组织。业务 QWidget 的尺寸策略、内部布局和样式由组件继续掌控。额外以 `(id,type)` 复用和暂存提交提供对象身份保证。

工作台已支持拖动业务组件进行结构编辑。宿主分隔条由 Qt 管理，布局协议仍未开放自由缩放、二维网格、响应式换行或增量更新。项目当前约束及后续方向见[架构决策](../adr/)、[后续扩展方案](../evolution-and-scaling-plan.md)。
