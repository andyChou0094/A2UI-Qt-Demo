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

### Requirement: 语义 no-op 语料生成、真实重放与结果统计必须可审计
系统 SHALL 从已观察的语义 no-op 或能力边界样本生成固定版本的验证语料；每条记录 SHALL 包含稳定样本 ID、来源样本 ID、脱敏 Prompt、固定 current Surface/fixture、能力类别、表达形态和可执行 oracle。生成过程 SHALL 使用固定 seed 或等价的可重复变换，且 SHALL NOT 改写 `provider-regressions-v1`。

系统 SHALL 对同一语料分别执行离线能力门禁和经授权的真实 Provider `/compose` 重放。离线结果 SHALL 验证 Guard 判定、错误合同、Provider/Compiler/Renderer 调用次数和 Surface/主题状态；真实重放 SHALL 记录实际 Provider 是否被调用、首个失败阶段、最终 Surface 的意图结果和响应耗时。真实请求失败、无凭据或预算不足 SHALL 被单独标记为阻塞/未执行，不得冒充通过。

结果报告 SHALL 按语料版本、运行 ID、能力类别和表达形态给出固定分母，以及正确受控拒绝、误拒绝、`unknown`、漏判语义 no-op、下游零调用和状态保留的分子与比例；真实 Provider 结果还 SHALL 给出完成数、transport/timeout/parse/semantic/compilation/final-validation 首失败阶段和 `count/min/p50/p95/max`。历史 v1、离线 v2 和真实重放的统计 SHALL 分开呈现。

#### Scenario: 从历史 no-op 生成可重放语料
- **WHEN** 以 `PB-048` 等已观察样本和当前能力策略运行固定 seed 的语料生成器
- **THEN** 生成记录包含稳定来源与 oracle，重复生成字节一致，且 `provider-regressions-v1` 保持不变

#### Scenario: 真实重放证明门禁发生在 Provider 之前
- **WHEN** 对包含明确关闭能力的语料样本执行真实 `/compose` 重放
- **THEN** 实际 Provider 请求数为 0，返回稳定 `unsupported_capability` 或兼容的 `unsupported_layout`，且不产生 Surface；缺少真实运行条件时样本被标记为未执行而不是通过

#### Scenario: 统计识别语义 no-op 而非只看 DSL 合法
- **WHEN** 某个允许进入 Provider 的样本返回语法合法但未满足 Prompt 变化的等价 Surface
- **THEN** 报告将其计入语义 no-op 分子并使该运行失败或进入待处置列表，同时保留 Prompt、oracle、首失败阶段和脱敏证据
