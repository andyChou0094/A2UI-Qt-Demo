# 评测数据索引

先按问题查原始材料。评分定义、结论和重跑命令统一见[验证与评测报告](../verification-and-evaluation.md)。历史材料保留当时的配置和界面，不能代表后续变更已验收。

## 功能与工作台

| 要核对的问题 | 证据 |
|---|---|
| 模块装配和监测组件是否能编排 | [独立监测输入](../../shared/evaluation/monitoring-composition-v1.json) · [监测 HTTP/Qt 回放](widget-integration/monitoring-offline.json) · [旧组件回放](widget-integration/legacy-intent-offline.json) |
| 组件市场、拖动和预设是否可用 | [归档前回放和界面截图](../../artifacts/component-market/archive-recheck-20261223/) |
| 个人会话能否重启恢复、隔离和处理过期响应 | [联合结果](../../artifacts/user-session-persistence/joint/result.json) · [注册复验](../../artifacts/user-session-persistence/registration/result.json) · [容量摘要](../../artifacts/user-session-persistence/capacity-summary.txt) |

## 模型输出与并发

| 用途 | 输入和报告 |
|---|---|
| 五组件历史语料与固定评分 | [140 条输入](../../shared/evaluation/provider-intent-coverage-v1.json) · [语料摘要](../../shared/evaluation/provider-intent-coverage-v1.sha256) · [真实首轮](../provider-intent-coverage-v1-real-results.json) · [真实复验](../provider-output-reliability-real-results.json) |
| 离线合同与故障注入 | [24 条语料](../../shared/evaluation/composition-regressions-v2.json) · [统一合同结果](widget-integration/legacy-unified-offline.json) |
| 模型等待、过载及业务轮询 | [S0、A1、A0 对照](composition-concurrency/README.md) · [真实多工作台](composition-concurrency/real-live-20261223/README.md) · [模拟容量阶梯](composition-concurrency/capacity-sweep-20261223/README.md) |

## 可导入与故障样本

- [合法 SurfaceSpec](../../shared/fixtures/surface-spec/valid/)用于导入、重排和边界测试，先确认当前配置启用了样本中的全部类型。[非法 SurfaceSpec](../../shared/fixtures/surface-spec/invalid/)用于测试字段、引用、深度和节点数拒绝。
- [历史合法布局](provider-valid-surfaces/)与[被拒绝的 LayoutPlan](rejected-layout-plans/)来自[早期 50 样本报告](../provider-baseline-results.json)。只有完整 SurfaceSpec 可以导入。LayoutPlan 用于计划层故障注入，不能当作工作台布局文件。
