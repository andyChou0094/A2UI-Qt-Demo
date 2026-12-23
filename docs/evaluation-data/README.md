# 评测数据索引

更新日期：2026-12-23


组件模块化验收数据（2026-12-22）保存在 [widget-integration](widget-integration/) 下，其中 `legacy-intent-offline.json` 包含 140 条受控假回包与原真实 envelope 离线重放、`legacy-unified-offline.json` 保留 24 条统一合同结果、`monitoring-offline.json` 记录独立监测语料九条 HTTP/Qt 结果。判分与结果见[验证与评测报告](../verification-and-evaluation.md#组件模块化离线验收2026-12-22)。

## 当前语料与报告

| 资产 | 作用 |
|---|---|
| [provider-intent-coverage-v1.json](../../shared/evaluation/provider-intent-coverage-v1.json) | 冻结 140 条 Prompt、类别、fixture 与 oracle，[摘要](../../shared/evaluation/provider-intent-coverage-v1.sha256) |
| [最新真实复验](../provider-output-reliability-real-results.json) | 实际模型响应、调用参数、HTTP 回包与 Qt 结果 |
| [首轮真实评测](../provider-intent-coverage-v1-real-results.json) | 相同语料的独立对照基线 |
| [统一合同语料](../../shared/evaluation/composition-regressions-v2.json) | 24 条离线合同与故障回归 |
| [组件市场归档复验](../../artifacts/component-market/archive-recheck-20261223/) | 2026-12-23 受控离线与历史回包重放报告、模块装配及市场/编辑截图证据 |
| [编排并发模拟](composition-concurrency/) | S0、A1、A0 原始请求、回包与资源探针；单独的故障与恢复证据 |
| [真实 Provider 多工作台并发闭环](composition-concurrency/real-live-20261223/) | 40 条实际 Qt 请求、32 次真实模型调用、8 条过载；合法率、提交率、时延、资源和历史配对 |
| [8／16／32／64 路阶梯复验](composition-concurrency/capacity-sweep-20261223/) | 2160 次 HTTP 请求、240 次真实 Qt 回调，含 64 路同步轮询隔离诊断、资源探针及容量建议 |

运行统计、判分口径及剩余问题见[验证与评测报告](../verification-and-evaluation.md)。

## 可导入与故障样本

| 文件 | 数量 | 用途 |
|---|---:|---|
| [合法 SurfaceSpec fixture](../../shared/fixtures/surface-spec/valid/) | 7 | 可直接导入，含嵌套、权重、空布局和多实例 |
| [非法 SurfaceSpec fixture](../../shared/fixtures/surface-spec/invalid/) | 11 | 验证环、多父节点、字段或属性越界等拒绝边界 |
| [历史合法 Provider Surface](provider-valid-surfaces/) | 40 | 可直接导入的 SurfaceSpec 派生副本 |
| [历史被拒绝 LayoutPlan](rejected-layout-plans/) | 9 | 计划层故障注入，验证 Grid/Dock/Splitter 等越界和未知组件 |

历史派生文件来源为 [50 样本原始报告](../provider-baseline-results.json) 和 [对应语料](../../shared/evaluation/provider-baseline-v1.json)。PB-048 是结构合法但未实现样式请求的早期语义 no-op 证据。当前统一能力门控已有对应拒绝回归。PB-008 在传输阶段失败，没有有效 Plan 或 Surface。派生副本只由原始数据重新提取，保留当时的行为和证据。
