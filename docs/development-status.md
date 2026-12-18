# 开发状态

更新日期：2026-12-18

## 当前完成度

已完成并归档的主要实现 change 包括以下内容。

- `build-controlled-qt-composition-demo`：58/58，归档于
  `openspec/changes/archive/2026-08-18-build-controlled-qt-composition-demo/`。
- `enable-ubuntu-runtime-and-polish-frontend`：66/66，归档于
  `openspec/changes/archive/2026-08-24-enable-ubuntu-runtime-and-polish-frontend/`。
- [`reject-unsupported-capabilities`](../openspec/changes/archive/2026-09-18-reject-unsupported-capabilities/) 建立首版能力策略、拒绝合同及最小回归。

- [`add-llm-intent-classifier`](../openspec/changes/archive/2026-12-18-add-llm-intent-classifier/)（18/18）：将意图判断和布局生成合并为一次 LLM 调用，增加封闭的 `decision/capabilities` 元数据校验，并保留原 LayoutPlan 编译与 Qt 原子提交链路。组件增删、位置、Row/Column 和宽度比例进入原编排流程，关闭能力与不确定响应在 DSL 解析前失败。

当前活动 change [`expand-provider-intent-coverage`](../openspec/changes/expand-provider-intent-coverage/) 已完成规划，待实施。计划扩充真实 Prompt 语料至 140 条，覆盖明确合法、越界、未注册组件、模糊编排及闲聊，补齐分类响应、非法 DSL 兜底和真实 Qt 渲染验收。本节验证摘要仍指已归档的统一 LLM change。

当前应用为单一动态 HostShell，包含自然语言编排、SurfaceSpec 导入/导出/恢复默认、五类业务
QWidget、稳定 ID Reconciliation 以及后端介导的计算记录闭环。

## 验证摘要

- Backend unit 72/72、integration 24/24。
- GCC 7.3.0 与 9.3.0 frontend CTest 各 12/12，GCC 9.3.0 三档缩放截图冒烟 15/15，源码策略与 OpenSpec strict validate 通过。
- 统一模型离线固定语料 24/24，`PB-048` 拒绝回归通过，合法 2:1 宽度比例及业务 QWidget 状态保护得到验证。
- 真实统一模型重放未执行（0/17），离线启用门槛通过，真实启用门槛待验证。
- 历史 Provider 七场景和 50 样本结果仍作为旧合同的审计记录。

完整数字、指标定义、七场景、50 样本、问题和兜底只在
[验证与评测报告](verification-and-evaluation.md) 维护。

## 当前限制

- SurfaceSpec v0 只支持单 `main` Surface 和递归 Row/Column。
- Grid、跨行列、重叠、wrap、Splitter、Dock、响应式断点、任意样式和脚本被拒绝。
- 合法 DSL 仍需满足用户意图。`PB-048` 历史语义 no-op 已由统一响应离线回归覆盖，真实模型漏报关闭能力的风险仍待评测。
- Provider 存在传输失败和长尾响应，需继续协调前后端超时预算。
- Qt 5.12.8 及相关基础系统已停止常规支持，当前基线只用于 Demo 兼容与可重现性验证。
- 未认证本单位真实 QWidget、第三方二进制插件、生产权限/网络和供应链。

业务背景、设计来源、数据流、模块边界和后续两条主线见[技术架构](technical-architecture.md)。
