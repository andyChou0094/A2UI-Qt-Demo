## ADDED Requirements

### Requirement: PB-048 新行为使用独立 v2 回归验证
系统 SHALL 在不改写 `provider-regressions-v1` 历史记录的前提下，为 `PB-048` 建立独立的 v2 最小回归。该回归 SHALL 验证能力门禁在真实 Provider 之前生效，而不是通过 Provider 偶然拒绝、返回非法 DSL 或生成等价 Surface 获得通过。

#### Scenario: PB-048 回归不产生外部调用或提交
- **WHEN** v2 回归以“给页面设置蓝色背景和自定义字体”和固定 current Surface 执行
- **THEN** 结果为 `unsupported_capability`、`stage=intent`、`reason=appearance.style`，Provider 调用数为 0、Compiler 调用数为 0、Renderer 应用数为 0，且 Surface 与主题保持不变

#### Scenario: 历史审计结果保持不变
- **WHEN** 新的 v2 回归数据加入仓库
- **THEN** `provider-regressions-v1` 继续记录当时观察到的语义 no-op 和旧预期，不被新合同静默覆盖

### Requirement: 能力门禁具有最小确定性冒烟集
能力门禁的离线冒烟 SHALL 至少覆盖关闭能力直接表达、样式同义表达、否定表达、支持与关闭能力混合、合法组件名称碰撞和 Prompt injection，并 SHALL 同时断言最终错误、外部调用次数和页面状态。

#### Scenario: 离线门禁发现假成功回归
- **WHEN** 任一应拒绝样本调用了 Provider、产生了 Surface 或允许 Renderer 应用结果
- **THEN** 本次冒烟失败并阻断 change 完成，不得以“SurfaceSpec 合法”替代意图边界通过
