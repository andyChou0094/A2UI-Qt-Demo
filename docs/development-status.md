# 开发状态

更新日期：2026-12-23

## 当前交付

Demo 已形成单一 HostShell、三个可选模块与十类业务 QWidget、统一 WorkspaceController、自然语言受控编排、组件市场、受控手动布局编辑和 DSL 文档操作。计算记录、监测选择和告警确认构成独立业务闭环。核心实现包括封闭 Catalog/能力门控、单次 LLM 生成、确定性稳定 ID、两侧校验与 Qt 原子提交；组件市场点击添加与手动编辑共用确定性编译，可信预设复用文档校验；所有布局来源复用有效 Surface 版本与统一提交合同。

已归档的 [`improve-provider-output-reliability`](../openspec/changes/archive/2026-12-21-improve-provider-output-reliability/) 完成系统 Prompt 合同、空业务布局备用跳过、中文失败反馈及 Provider 审计。15/15 个任务完成，真实冻结 oracle 138/140、原模型计划 85/85 合法、55/55 安全拒绝。用户确认本轮验收通过。两个类别标注边界待复核，数据集更新及真实重新评测转入后续扩展方向。

全面数字和问题证据统一见[验证与评测报告](verification-and-evaluation.md)。

## 当前业务边界与后续

目前限于单一 Surface、十类 Demo 组件、Row/Column 和受控属性。组件边缘拖拽缩放、手动布局属性编辑以及编排暂停/恢复暂缓。真实业务组件、生产权限、复杂布局及多用户容量仍待按需求认证。

Backend 的 `/compose` 已使用原生异步 Provider I/O、有限在途容量和总期限保护，Qt 非阻塞等待响应；工作台在编排过程中禁用其他布局操作，业务组件继续独立运行。会话历史及布局自动持久化、跨轮次对话记忆尚待实施。

下一阶段按用户认证、会话管理及持久化、布局收藏、对话短期记忆评估推进，详细目标及验收条件见[下一步工作清单](next-development-tasks.md)。其他扩展方向按真实业务需求与评测证据另行评估。

## 实施记录

| 已完成 Change | 交付与验证状态 |
|---|---|
| [`standardize-widget-integration`](../openspec/changes/archive/2026-12-22-standardize-widget-integration/) | 30/30，2026-12-22 归档并同步主规格。统一模块元数据、Effective Catalog、Factory/Adapter、业务模块装配与 WorkspaceController。实施及审查提交 `e6506ab`，改造前回滚点 `255f1f0`。独立组件接入认证与故障保护见[审查报告](widget-integration-review.md)。 |
| [`add-component-market`](../openspec/changes/archive/2026-12-23-add-component-market/) | 27/27，2026-12-23 归档并同步主规格。组件浏览/搜索/添加、可信预设、`POST /surface/compile`、受控拖拽编辑及最新 DSL 同步通过归档前复验。详见[组件市场与手动编辑验收](verification-and-evaluation.md#组件市场与手动编辑离线验收2026-12-22)。 |
| [`async-composition-execution`](../openspec/changes/archive/2026-12-23-async-composition-execution/) | 21/21，原生异步模型等待、请求级测量、有限准入、期限保护和双工作台连续性验证；32 次真实模型调用补充验收通过，默认四路并发。同步回滚点 `2553a01`，详见[并发模拟评测](evaluation-data/composition-concurrency/)。 |

初始受控 Qt Demo、Ubuntu 运行、能力越界、统一 LLM 调用与五类意图覆盖等历史变更均已在 [OpenSpec 归档](../openspec/changes/archive/) 保存。业务合同以 [OpenSpec 主规格](../openspec/specs/) 为依据；机制及原理见[技术架构](technical-architecture.md)。
