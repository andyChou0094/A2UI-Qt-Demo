# 技术架构

更新日期：2026-12-21

## 业务目标与架构

存量 QWidget 同时承载显示、内部布局、局部状态、信号槽与 Service 调用。项目将动态工作台组织与这些既有业务职责隔离，允许 Agent 重排和增删已批准的完整业务组件。开发者维护 Catalog、工厂和能力策略，Qt 自身继续管理业务对象与几何布局。

```text
HostShell（Prompt + 当前 Surface）
    │ POST /compose
    ▼
Agent Service
    ├─ Effective Catalog / Capability Policy
    ├─ LLM Adapter → 意图元数据门控
    ├─ LayoutPlan Parser / Validator → Surface Compiler
    └─ SurfaceSpec Validator
    │ 完整 Surface + 可选 notice 或结构化错误
    ▼
CompositionClient → Qt Validator → Renderer / Reconciliation
                                         │
                                   WidgetRegistry
                                         ▼
                 Calculator / History / Stats / Clock / NotePad
```

| 模块 | 职责与实现位置 |
|---|---|
| HostShell / CompositionClient | Prompt、请求状态、最后有效 Surface、诊断与文档操作（`frontend/app/`、`frontend/composition/`） |
| Backend Agent Service | 模型调用、元数据门控、计划校验、编译、服务端文档 API（`backend/agent_service/`） |
| Catalog / Policy / Schema | 共享的组件、能力和交换合同（`shared/catalog/`、`shared/protocol/`、`shared/schema/`） |
| Qt Validator / Renderer / Registry | 对目标做独立校验，通过可信工厂构建候选树并提交（`frontend/composition/`） |
| 业务 QWidget / CalculationService | 保有内部行为、状态与既有业务 API（`frontend/widgets/`、`frontend/services/`） |
| Calculation API / Repository | 计算记录 CRUD、摘要及 SQLite 持久化（`backend/mock_business_api/`） |

体系借鉴 Catalog、声明式结构、稳定 ID 和原生 Renderer，决策依据见[外部布局模型调研](research/generative-ui-layout-comparison.md)与[ADR](adr/)。依赖与 ABI 见[工具链矩阵](toolchain-matrix.md)。

## 受控生成合同

### Catalog 与 Effective Catalog

[Component Catalog](../shared/catalog/component-catalog.json) 描述已批准的业务叶类型。`catalogVersion` 为 `0.1`，`components` 中包含 `type`、`version`、`description`、`multiple`、`allowedDisplayFields` 和 `layoutHints`。`type` 与 Qt Registry 对应，`multiple` 约束实例数量。描述和布局提示用于生成上下文，当前业务叶无开放的显示属性。

Effective Catalog 是运行时提供给模型的可用组件定义。LayoutPlan 和 SurfaceSpec 还需通过实际类型及实例数量的校验，Qt 工厂进一步限定可实例化类型。Row/Column 为 Renderer 自有容器。

### Capability Policy 与统一意图元数据

[Capability Policy](../shared/protocol/composition-capabilities-v0.1.json) 规定注册动作及其启用状态。允许组件选择、增删、Row/Column 和受控几何属性。样式、行为、代码、外部数据与协议外布局为关闭能力。

LLM Adapter 将 Prompt、当前 Surface、Effective Catalog 和能力策略交给 Provider，一次生成五个同级字段 `decision`、`intentKind`、`capabilities`、`version`、`root`。系统 Prompt 使用完整 JSON 示例、节点职责和合法属性枚举约束输出。

| `intentKind` | 决策与能力约束 | 行为 |
|---|---|---|
| `layout` | `allow`，非空且全部启用 | 通过完整计划链路才可返回 Surface |
| `ambiguous_layout` | `allow`，非空且全部启用 | 合法计划成功时附 `ambiguous_layout` 提示 |
| `unsupported_capability` | `reject`，至少一个关闭能力 | `unsupported_capability`，纯协议外布局用 `unsupported_layout` |
| `unknown_component` | `reject`，空数组或全启用 | `unknown_component` |
| `non_layout` | `reject`，空数组 | `non_layout_request` |

元数据必须属于封闭枚举，能力 ID 唯一且已注册。已确认的关闭能力优先拒绝整个混合请求。拒绝类在计划解析前结束。无效 JSON、额外字段、元数据冲突或 Provider 无可靠响应时返回 `intent_uncertain`。详见[响应 Schema](../shared/schema/composition-response-v0.schema.json)和 [Adapter](../backend/agent_service/llm_adapter.py)。

Provider 复用本地配置，当前 DeepSeek 示例模型名为 `deepseek-flash`，Chat Completions 请求使用 JSON object。实际请求参数与响应模型身份的审计口径见[评测报告](verification-and-evaluation.md#provider-输出可靠性真实复验)。

### LayoutPlan：受限意图计划

允许响应中的 `version/root` 组成 LayoutPlan，版本固定为 `0.1`。它是递归节点树，由以下三类节点构成。

| `kind` | 必需字段 | 约束 |
|---|---|---|
| `layout` | `kind/type/children` | type 为 Row/Column，无 id，允许 gap/align/justify |
| `existing` | `kind/type/id` | 引用当前 Surface 中同 type 的业务叶，ID 不得重复引用 |
| `new` | `kind/type` | 新业务叶必须属于 Catalog，Compiler 分配最终 ID |

三类非根节点均允许整数 `weight`。计划最多 32 个节点、8 层深度，业务叶遵守 `multiple`。禁止任意业务参数、代码或样式字段。权威定义为 [LayoutPlan Schema](../shared/schema/layout-plan-v0.schema.json) 与[校验实现](../backend/agent_service/layout_plan.py)。

### SurfaceSpec：完整渲染目标

Compiler 输出 `version=0.1`、`surfaceId=main`、`root` ID 和平铺 `nodes`。所有节点具唯一 `id`、`type`，只有布局节点通过有序 `children` 引用子节点。业务叶携带受控 weight。完整 Surface 可以独立校验与导入，不包含组件瞬时状态、业务数据或 Provider 配置。

Python 与 Qt Validator 均检查封闭字段、类型、实例数量、节点与深度限制，以及引用存在、ID 唯一、root 无父、其余节点单父、无环、全部可达。根节点无 weight。JSON Shape 与图约束共同保证 Renderer 所接收的目标是有限布局树。

详见 [SurfaceSpec Schema](../shared/schema/surface-spec-v0.schema.json)、[布局语义](../shared/protocol/layout-semantics.md)及[合同 Fixture](../shared/fixtures/surface-spec/)。

## QWidget 几何布局与身份保护

### 布局字段与 Qt 映射

Row 对应 `QHBoxLayout`，Column 对应 `QVBoxLayout`，有序 children 决定主轴位置。嵌套容器表达多级布局。

| 属性 | 规则 |
|---|---|
| `gap` | `none/small/medium/large` 映射 0/4/8/16 逻辑像素，默认 medium，作用于直接子项间距 |
| `align` | `start/center/end/stretch` 控制交叉轴对齐，默认 stretch，保留原 QWidget 的 QSizePolicy |
| `justify` | `start/center/end/spaceBetween/spaceAround/spaceEvenly` 控制主轴剩余空间，默认 start |
| `weight` | 非根节点使用 0–10 整数，直接兄弟节点按相对伸展分配。存在正 weight 时父容器 justify 必须为 start |

Renderer 对无正 weight 的布局用 spacer 表达 justify，容器 margin 固定为 0。最终尺寸仍服从 QWidget 的 `sizeHint`、minimum/maximumSize、`QSizePolicy` 和嵌套约束。权重表达相对伸展意图。外层 `QScrollArea` 保证过大内容可达。

### 稳定 ID 编译与事务式 Reconciliation

Compiler 以确定性顺序遍历计划，复用已验证的 existing 业务 ID。新叶采用 type 对应前缀加未占用正整数，布局容器使用 `layout-N`。相同输入可重放为相同目标。

Renderer 按 `(id,type)` 匹配活跃与目标业务叶。键相同即复用原 QWidget。新键创建、同 ID 异类型替换、移除的叶子在成功提交后销毁。容器由 Renderer 管理，可重新构造。

提交分两阶段。先在独立暂存树中新建容器与新组件，复用位置使用占位项。工厂或构建失败时丢弃暂存树。完整暂存成功后迁入既有对象、切换活动树、释放旧容器并尽量恢复焦点。原组件内部输入、草稿、计时等随对象保留。布局事务与业务数据持久化各自负责自己的状态。

### 示例：计算器左、历史右，宽度 2:1

模型对该请求生成的允许计划部分可采用以下结构。

```json
{
  "version": "0.1",
  "root": {
    "kind": "layout", "type": "Row", "justify": "start",
    "children": [
      {"kind": "existing", "type": "Calculator", "id": "calculator-main", "weight": 2},
      {"kind": "existing", "type": "CalculationHistory", "id": "history-main", "weight": 1}
    ]
  }
}
```

Compiler 分配布局 ID，生成有序引用图 `layout-N → [calculator-main, history-main]`，保留两个业务 ID。Qt 复用两个对象，QHBoxLayout 设置 stretch 2:1。实际尺寸由组件自身几何约束决定。可导入样本见 [weighted-highlight.json](../shared/fixtures/surface-spec/valid/weighted-highlight.json)。

## 业务交互与失败保护

### 模糊编排及失败

可信模糊意图的合法模型计划正常提交。原计划失败时，Agent 校验当前 Surface。含注册业务叶时可由现有布局关系重建备用 LayoutPlan，经原 Parser、Compiler、Validator 复核后返回 `ambiguous_layout_fallback`。空业务布局（含嵌套空容器）跳过备用，记录 `fallbackSkipReason=empty_current_surface`，保留首失败错误码并返回 HTTP 422。合法清空页面的原计划仍可提交。

HTTP、模型、校验或暂存失败时活动 Surface 保持不变，HostShell 提示原因并恢复操作入口。每次编排最多一次模型调用。Qt 只在 Renderer 真正应用目标后显示成功或受控提示。页面主题由可信宿主维护。

### 文档与业务服务

- 导入（最大 64 KiB UTF-8 JSON）经 `/surface/import` 与 Qt 双重校验后提交，导出经 `/surface/export` 复核并由 QSaveFile 原子保存，恢复默认使用 [共享默认 Surface](../shared/default-surface.json)。
- Calculator 通过既有业务 API 写入有效计算记录，History/Stats 独立读取 SQLite 后端查询结果，组件间没有因重排产生新的网络或数据绑定合同。
- Provider Key 只由后端和验收进程读取，编排请求发送给可信本地服务。业务 DSL 不包含鉴权、URL/method、脚本、Action 或 QSS。

## 当前边界

当前只处理单一 `main` Surface、五类 Demo QWidget、Row/Column 与受控布局属性。任意样式、Grid/Dock/Splitter、重叠、响应式断点、动态业务逻辑等均未开放。真实存量 QWidget 的 GUI 线程、parent/reparent、依赖 ABI、业务权限、复杂 native 控件与生产级并发仍需认证或扩展。

当前能力的可验证结论见[评测报告](verification-and-evaluation.md)，业务需求与演进模式见[后续扩展方向](evolution-and-scaling-plan.md)。
