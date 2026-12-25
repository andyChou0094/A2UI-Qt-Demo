# 下一步工作清单

## 最近归档

[环境监测增强与工作台体验优化](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/proposal.md)已于 2026-12-25 归档，任务清单见[归档任务](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/tasks.md)，要求已同步到主规格。验收结果见[验证与评测报告](verification-and-evaluation.md#监测增强工作台预览与个人收藏验收2026-12-25)，截图与原始输出在 [artifacts/enhance-monitoring-and-workspace](../artifacts/enhance-monitoring-and-workspace/)。当前能力和边界见[开发状态](development-status.md)。

## 复核入口

如需复核本次交付，先读[设计决策](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/design.md)，再按下面的路径核对实现和测试；当前行为以[主规格](../openspec/specs/)为准。

| 顺序与范围 | 修改入口 | 先验证什么 |
|---|---|---|
| 1. [模拟与告警规则](../openspec/specs/monitoring-demo-widgets/spec.md) | [模拟服务](../backend/business/monitoring/service.py) · [监测 API](../backend/business/monitoring/router.py) | [监测单元测试](../backend/tests/unit/test_monitoring.py) 覆盖四类边界、持续越限、恢复后重触发和满载淘汰；[接口测试](../backend/tests/integration/test_widget_profiles.py)验证阈值、恢复与确认响应 |
| 2–3. 共享选择与五类组件 | [快照与选择](../frontend/features/monitoring/MonitoringService.cpp) · [列表与图表](../frontend/features/monitoring/MonitoringRegistration.cpp) | [Qt 监测测试](../tests/frontend/test_widget_modules.cpp)覆盖非法快照/重启/乱序响应、跨点定位、按点计数、筛选、列表阅读位置、单/多趋势、详情单独使用、确认中改选与失败重试 |
| 4. [编辑与预览展示](../openspec/specs/host-ui-presentation/spec.md) | [把手](../frontend/app/HostShell.cpp) · [预览](../frontend/app/WorkspaceWindow.cpp) · [主题](../frontend/app/theme.qss) | [宿主测试](../tests/frontend/test_host_shell.cpp)、[市场测试](../tests/frontend/test_component_market.cpp)和[工作台测试](../tests/frontend/test_workspace_window.cpp)覆盖把手状态、只读预览卡片与来源切换；三档缩放截图见验收记录 |
| 5. [布局收藏](../openspec/specs/layout-favorites/spec.md) | [个人数据仓库](../backend/workspace/repository.py) · [个人客户端](../frontend/app/PersonalDataClient.cpp) · [预览与提交](../frontend/app/WorkspaceWindow.cpp) | [仓库测试](../backend/tests/unit/test_workspace_repository.py)、[API 测试](../backend/tests/integration/test_workspace_api.py)和[工作台冒烟](../scripts/run_workspace_session_smoke.py)覆盖旧库升级、双账号隔离、源会话删除、重启复用、失效快照和无模型调用 |
| 6. 联合验收 | [回归命令](verification-and-evaluation.md#复现入口) · [运行冒烟](ubuntu-runtime.md#维护与接口回环) | 双 GCC CTest、Backend 套件、六种启动配置截图和离线语料回归 |
| 7. [登录反馈](../openspec/specs/user-authentication/spec.md) · [编排终止](../openspec/specs/agent-surface-composition/spec.md) | [认证窗口](../frontend/app/WorkspaceWindow.cpp) · [宿主终止](../frontend/app/HostShell.cpp) · [CompositionClient](../frontend/composition/CompositionClient.cpp) · [compose 路由](../backend/agent_service/router.py) | [工作台登录测试](../tests/frontend/test_workspace_window.cpp)、[客户端取消测试](../tests/frontend/test_composition_client.cpp)、[宿主取消测试](../tests/frontend/test_host_shell.cpp)、[并发取消测试](../backend/tests/integration/test_composition_concurrency.py)和工作台冒烟 |

### 受控复核示例

[Qt 监测测试](../tests/frontend/test_widget_modules.cpp)中的 `monitoringSharedContextAndAlarmDetail` 用固定快照构造 B 区湿度从 82.6% 持续超限后回落至 68.3% 的序列：从 A 区选择该条已恢复但待确认的高湿告警后，监测点、概览、单趋势图和详情同步；列表切换范围或筛选时不会误选其他记录。`monitoringTrendWindowAndLatestEvent` 覆盖最新采样与选中事件重合及事件滑出趋势窗口。

### 复跑验证

使用[预检环境](ubuntu-runtime.md#复用预检环境)中的 `workspace_python` 和 `runtime_root`，在仓库根目录执行[复现入口](verification-and-evaluation.md#复现入口)中的 Backend、Qt CTest 和界面冒烟命令。修改 C++ 后需先[重新构建](getting-started.md#1-构建和预检)。

### 进度与校验

以下命令只读取计划和校验规格。

```bash
openspec list --json
openspec validate --all --strict
```

监测阈值配置、告警等级、通知推送、真实设备接入、告警持久化以及收藏共享、标签和版本管理均未列入当前范围。

## 后续评估

对话短期记忆尚未立项。若出现“刚才新增的那个组件”等指代错误，可对照当前输入与完整布局、追加近期输入、追加近期输入及实际布局变化摘要三种方式。比较任务满足率、错误拒绝、时延和上下文成本，同时验证手动编辑后的当前布局仍优先。其他候选方向见[后续扩展方向](evolution-and-scaling-plan.md)。

<a id="一异步化改造与并发模拟测试"></a>
<a id="二用户认证会话管理及持久化已实施"></a>

## 已归档事项

旧清单中的[异步编排](../openspec/changes/archive/2026-12-23-async-composition-execution/)、[个人会话](../openspec/changes/archive/2026-12-25-add-user-session-persistence/)和[环境监测增强与工作台体验优化](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/)已交付。对应决策与经验见[历史路线回顾](change-implementation-roadmap.md)。
