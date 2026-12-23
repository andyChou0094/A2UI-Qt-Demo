# A2UI Qt 受控组件编排 Demo

本项目面向已有 C++/Qt 业务系统，验证如何在保留存量 QWidget 内部实现、业务状态和服务调用的前提下，让 Agent 根据自然语言动态组合工作台。应用开发者控制可编排的组件和能力，模型负责表达布局意图，确定性代码负责生成、校验与提交界面。

## 当前能力

- 支持三个可选业务模块、十类 Demo 组件的选择、增删、独立实例和重排。计算、本地工具与环境监测可以独立启用或自由混排。用 Row/Column 表达上下、左右、侧栏、2×2 与相对权重布局。
- 重排时复用业务 QWidget，保留同一实例的输入、草稿、计时等状态。计算记录经后端持久化并由历史和统计组件独立读取；环境监测支持模拟温湿度、趋势、共享选择和告警确认。
- Backend 原生异步等待模型，支持多工作台独立编排，有限在途准入和 Provider 总期限保护；服务繁忙时即时反馈，已有业务组件继续交互。
- 支持 SurfaceSpec 导入、导出和恢复默认。任何未通过校验或无法提交的目标均保留最后有效页面。
- 对关闭能力、未注册组件及非编排请求提供可解释的拒绝。模糊请求可应用合法模型布局。模型计划非法时，在当前有业务组件的条件下尝试受控备用布局。
- 通用工作台提供可折叠组件市场：按模块浏览、搜索已启用组件并显示用途、实例限制和可添加状态；支持点击添加、从市场拖入，以及可应用的计算、工具、监测、混合、兼容和空白预设。
- 手动布局编辑通过显式入口、拖拽把手和落点/方向预览完成同容器排序、跨容器移动、边缘插入、正交嵌套和删除；不直接修改活动 QWidget 树，失败保留最后有效页面和业务状态。模型编排请求执行期间禁用手动编辑，手动编辑成功后当前 Surface DSL 同步到后续 AI 请求。

当前开放能力限定在有效 Catalog 授权的组件和布局范围内，任意样式、脚本、业务 Action、外部数据请求、Grid/Dock/Splitter 等尚未开放；组件边缘拖拽缩放也尚未开放，尺寸仍由 Row/Column 权重与业务 QWidget 自身尺寸策略决定。真实存量 QWidget 的嵌入、状态、依赖及业务权限仍需逐类认证。

## 方案概览

```text
自然语言 + 当前 Surface + Catalog + Capability Policy
                 ↓
LLM（单次调用：意图元数据 + LayoutPlan）
                 ↓
意图门控 → 计划校验 → 确定性编译 → 完整 SurfaceSpec
                 ↓
服务端校验 → Qt 独立校验 → QWidget 复用与原子提交
```

组件市场点击添加和手动编辑从当前有效 Surface 构造目标 LayoutPlan，经 `POST /surface/compile` 确定性编译并进入同一个 WorkspaceController 提交入口，不调用模型；手动编辑与模型编排互斥，成功后当前布局 DSL 同步到下一次 AI 请求。两层 DSL 隔离模型规划与原生对象身份。Renderer 使用稳定 ID 和组件类型复用既有对象，WidgetRegistry 决定实际可创建的受信任组件。完整机制、字段和示例见[技术架构](docs/technical-architecture.md)。

## 快速体验

在仓库目录的 Ubuntu 图形终端执行以下命令。

```bash
scripts/start_ubuntu_demo.sh --preflight-only
scripts/configure_demo_provider.sh  # 自然语言编排可选配置
scripts/start_ubuntu_demo.sh
```

推荐 Provider 模型为 `deepseek-flash`，私有配置保存在 Git 忽略的 `config/provider.local.env`。无 API Key 仍可使用本地业务组件和 DSL 操作。默认启动混合预设；例如 `A2UI_WIDGET_PROFILE=monitoring scripts/start_ubuntu_demo.sh` 可独立体验监测。若缺少当前构建，先按[启动指南](docs/getting-started.md)完成受控 Qt/GCC 构建。

## 当前验证结论

2026-12-22 组件模块化及组件市场/手动编辑验收、2026-12-23 归档前复验结果见[验证与评测报告](docs/verification-and-evaluation.md)。归档前复验 Backend 单元 108/108、集成 45/45，双 GCC CTest 各 17/17，冻结语料受控离线回放 140/140，历史真实回包重放 138/140；未增加真实 Provider 请求，原冻结 140 条真实 Provider 与 Qt 联合评测结果仍为 138/140。

2026-12-23 同步 S0 回滚点为 `2553a01`，异步 A1/A0 对照完成。补充 32 次真实模型调用的多工作台闭环验证中，22/22 允许类实际渲染、10/10 拒绝准确，8 个过载请求零模型调用且状态保护正确。当前默认四路编排并发，实际收益与容量建议见[综合评测结论](docs/verification-and-evaluation.md#综合收益当前瓶颈与容量建议)。

评测口径、前后对照、原始回包与可复现入口统一见[验证与评测报告](docs/verification-and-evaluation.md)。

## 当前开发任务

[组件模块化接入与通用工作台架构改造](openspec/changes/archive/2026-12-22-standardize-widget-integration/)（30/30）和[组件市场与手动拖拽布局编辑](openspec/changes/archive/2026-12-23-add-component-market/)（27/27）均已通过验收并归档，相关主规格已同步。当前交付情况见[开发状态](docs/development-status.md)。

[异步化改造与并发模拟](openspec/changes/archive/2026-12-23-async-composition-execution/)（21/21）已通过本地验收并归档。下一阶段依次推进**用户认证、会话管理及持久化、布局收藏、对话短期记忆评估**，业务范围、实施步骤及验收条件统一见[下一步工作清单](docs/next-development-tasks.md)。

## 文档地图

| 阅读目标 | 文档 |
|---|---|
| 业务能力、协议、组件职责和算法 | [技术架构](docs/technical-architecture.md) · [组件接入指南](docs/widget-integration-guide.md) · [代码审查报告](docs/widget-integration-review.md) |
| 结论、覆盖、缺陷和真实评测证据 | [验证与评测报告](docs/verification-and-evaluation.md) · [评测数据索引](docs/evaluation-data/README.md) |
| 构建、配置、操作与常见问题 | [Ubuntu 启动指南](docs/getting-started.md) · [运行细节](docs/ubuntu-runtime.md) · [工具链矩阵](docs/toolchain-matrix.md) |
| 当前开发进度与下一阶段计划 | [开发状态](docs/development-status.md) · [下一步工作清单](docs/next-development-tasks.md) |
| 方案说明与答辩 | [面试答辩与证据口径](docs/interview-defense-guide.md) |
| 决策依据、历史和行为合同 | [生成式 UI 布局模型调研](docs/research/generative-ui-layout-comparison.md) · [ADR](docs/adr/) · [OpenSpec 主规格](openspec/specs/) · [OpenSpec 归档](openspec/changes/archive/) · [早期 A2UI 调研](A2UI调研.md) |

此前整理的[后续扩展方向](docs/evolution-and-scaling-plan.md)作为低优先级的可扩展能力参考，现阶段暂缓关注，后续有明确需求时再评估。[原实施路线图](docs/change-implementation-roadmap.md)保留供历史参考。
