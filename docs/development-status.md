# 开发状态

截至 2026-12-25，仓库有 19 项[主规格](../openspec/specs/)。下表按用户操作列出实际实现，规格链接描述预期行为。已知差距单列；最近归档的[环境监测增强与工作台体验优化](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/proposal.md)要求已同步到主规格。

## 业务功能与主规格

| 功能 | 当前实现 | 主规格 | 先看哪段代码 |
|---|---|---|---|
| 计算 | 本地四则运算，成功后写入记录。历史可刷新、编辑备注和删除，摘要展示总数与最近结果 | [业务组件](../openspec/specs/reusable-demo-widgets/spec.md) | [计算控件](../frontend/features/calculation/CalculationWidgets.cpp) · [计算 API](../backend/business/calculation/router.py) |
| 本地工具 | 时钟显示日期和时间，笔记按实例保留临时草稿 | [本地行为](../openspec/specs/reusable-demo-widgets/spec.md#requirement-有状态的本地行为) | [时钟与笔记](../frontend/features/local_tools/LocalToolWidgets.cpp) |
| 环境监测 | A、B、C 三区按 1–4 秒连续采样，逐点按高温、低温、高湿、低湿阈值记录、恢复和确认。共享选择上下文支持跨点告警、异常指标反查、单/多趋势、按点统计、范围与待确认筛选；历史满载优先淘汰已确认记录并继续接收新告警 | [监测组件](../openspec/specs/monitoring-demo-widgets/spec.md) | [模拟器](../backend/business/monitoring/service.py) · [共享状态](../frontend/features/monitoring/MonitoringService.cpp) · [五类组件](../frontend/features/monitoring/MonitoringRegistration.cpp) |
| 组件市场与布局编辑 | 按模块筛选、搜索、点击或拖入，支持预设、重排、嵌套和移除。编辑把手使用浅色描边、图标和中文文字，区分悬停、按下、焦点和禁用状态。暂不支持边缘缩放 | [市场](../openspec/specs/component-market/spec.md) · [手动编辑](../openspec/specs/manual-workspace-layout-editing/spec.md) | [市场面板](../frontend/app/ComponentMarketPanel.cpp) · [计划构造](../frontend/composition/LayoutPlanBuilder.cpp) · [宿主把手](../frontend/app/HostShell.cpp) |
| 编排与反馈 | 单次模型调用，区分明确、模糊、能力越界、未知组件及非布局请求。异步等待期间业务控件可操作，控制台可终止当前编排并恢复，服务端按请求标识或断开取消任务 | [编排](../openspec/specs/agent-surface-composition/spec.md) · [意图](../openspec/specs/semantic-intent-classification/spec.md) · [能力](../openspec/specs/composition-capability-policy/spec.md) · [并发](../openspec/specs/composition-concurrency/spec.md) | [编排端点](../backend/agent_service/router.py) · [Qt 客户端](../frontend/composition/CompositionClient.cpp) |
| 工作台与布局文件 | 单窗口、浅色主题、固定账号区、可折叠诊断，支持导入、导出和恢复默认。右侧只读预览将标题、来源、独立滚动和底部应用分开，卡片使用业务图标、中文名称和同类序号 | [宿主展示](../openspec/specs/host-ui-presentation/spec.md) · [布局管理](../openspec/specs/workspace-layout-management/spec.md) | [HostShell](../frontend/app/HostShell.cpp) · [WorkspaceWindow](../frontend/app/WorkspaceWindow.cpp) · [布局文件 API](../backend/agent_service/surface_documents.py) |
| 账号与个人会话 | 访客启动、注册登录、查询和删除会话、自动及手动保存、继续会话。登录失败保留认证窗口并在窗口内提示，可修改后重试。登录用户可按名称收藏当前有效布局，查询、预览、应用和确认删除个人收藏；历史与收藏共用只读预览和布局提交入口 | [认证](../openspec/specs/user-authentication/spec.md) · [工作会话](../openspec/specs/workspace-session-management/spec.md) · [收藏](../openspec/specs/layout-favorites/spec.md) | [WorkspaceWindow](../frontend/app/WorkspaceWindow.cpp) · [个人数据 API](../backend/workspace/router.py) · [收藏仓库](../backend/workspace/repository.py) |

## 基础能力与验证入口

| 开发关注点 | 主规格 | 实现或验证入口 |
|---|---|---|
| 增加组件、控制可用类型和实例数 | [模块接入](../openspec/specs/widget-module-integration/spec.md) | [接入指南与认证矩阵](widget-integration-guide.md) |
| 修改布局字段、编译和校验 | [受控协议](../openspec/specs/controlled-surface-protocol/spec.md) | [LayoutPlan 与编译器](../backend/agent_service/layout_plan.py) · [双端样本](../shared/fixtures/) |
| 重排保留状态、失败保护 | [安全渲染](../openspec/specs/safe-surface-rendering/spec.md) · [稳定身份](../openspec/specs/stable-widget-reconciliation/spec.md) | [提交控制器](../frontend/composition/WorkspaceController.cpp) · [渲染器](../frontend/composition/SurfaceRenderer.cpp) |
| 环境准备和模型验收 | [Ubuntu 运行](../openspec/specs/ubuntu-desktop-runtime/spec.md) · [Provider 验收](../openspec/specs/provider-runtime-acceptance/spec.md) | [运行细节](ubuntu-runtime.md) · [复现入口](verification-and-evaluation.md#复现入口) |

## 已知差距与规划边界

- **监测边界**。监测只在进程内保留每点最近 60 个样本和全局最近 50 条告警；服务重启后重新模拟，历史记录不持久化。阈值固定为演示规则，不提供阈值配置、告警等级、通知推送或真实设备接入。
- **恢复默认**。[宿主规格](../openspec/specs/host-ui-presentation/spec.md#requirement-用户可恢复可信默认排版)要求默认文档通过与导入相同的校验。当前按钮从可信资源读取并在 Qt 本地校验提交，不会像导入一样请求 `/surface/import`。涉及这一路径时应分别验证启动资源与运行时校验。
- **个人数据**。会话与布局收藏已持久化。收藏只关联用户，不共享、无标签和版本管理；快照不包含业务运行数据或笔记草稿。计算记录与模拟监测仍由各自业务服务管理。历史轮次没有作为多轮上下文发送给模型。

核对依据为当前工作区源码、主规格和[历史验收记录](verification-and-evaluation.md)。规格通过格式校验只说明文档结构有效，不能据此判定实现已通过所有场景。
