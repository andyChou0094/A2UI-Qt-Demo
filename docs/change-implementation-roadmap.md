# 历史路线回顾

原优先级清单已由实际交付记录取代。当前开发范围见[下一步工作清单](next-development-tasks.md)，未立项的想法见[后续扩展方向](evolution-and-scaling-plan.md)。

## 关键决策与经验

| 已归档变更 | 保留下来的设计经验 |
|---|---|
| [受控 Qt 编排](../openspec/changes/archive/2026-08-18-build-controlled-qt-composition-demo/) · [Ubuntu 运行](../openspec/changes/archive/2026-08-24-enable-ubuntu-runtime-and-polish-frontend/) | 先用固定布局验证原生控件能否复用，再接模型。固定工具链和运行资源有助于区分环境与布局问题 |
| [能力拒绝](../openspec/changes/archive/2026-09-18-reject-unsupported-capabilities/) · [单次意图判定](../openspec/changes/archive/2026-12-18-add-llm-intent-classifier/) | “返回合法 JSON”无法证明用户意图得到满足。关闭的能力需要明确拒绝，避免用等价布局冒充成功 |
| [语料扩展](../openspec/changes/archive/2026-12-21-expand-provider-intent-coverage/) · [输出可靠性](../openspec/changes/archive/2026-12-21-improve-provider-output-reliability/) | 单看总分会掩盖模型格式错误的修复。分开检查原计划、实际布局、意图类别和拒绝阶段 |
| [业务模块接入](../openspec/changes/archive/2026-12-22-standardize-widget-integration/) · [组件市场和手动编辑](../openspec/changes/archive/2026-12-23-add-component-market/) | 工厂只创建新控件。模型与手动操作共用编译和提交过程，后续请求才能基于相同布局继续工作 |
| [异步编排](../openspec/changes/archive/2026-12-23-async-composition-execution/) | 模型等待与业务查询消耗不同资源。对照实验需固定接纳量与模拟器配置，再分析业务轮询压力 |
| [账号与工作会话](../openspec/changes/archive/2026-12-25-add-user-session-persistence/) | 分开处理页面提交与历史保存。重试沿用原请求 ID，浏览历史只创建预览卡片，跨会话恢复建立新实例 |
| [监测增强、预览、收藏与编排控制](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/) | 监测以共享选择和按点统计呈现；编排等待可终止并按请求标识取消服务端任务；登录失败在同窗口内提示并重试；收藏复用只读预览与统一提交 |

## 可复查的版本

- 组件模块化前的基线为 `255f1f0`，实现及审查为 `e6506ab`。可从[组件审查记录](widget-integration-review.md)定位生命周期问题。
- 编排同步基线为 `2553a01`，异步实现与真实闭环为 `2401809`，容量阶梯复验为 `f18f8a9`。试验条件见[并发评测](evaluation-data/composition-concurrency/README.md)。
- 监测增强、预览与编排控制的实现说明见[技术架构](technical-architecture.md#环境监测)，验收证据见[验证报告](verification-and-evaluation.md#监测增强工作台预览与个人收藏验收2026-12-25)和[实测记录](../artifacts/enhance-monitoring-and-workspace/)。
- 测试日期和变更归档日期有时不同。按[评测报告](verification-and-evaluation.md)查证据，按[归档目录](../openspec/changes/archive/)查当时的设计和任务。
