## MODIFIED Requirements

### Requirement: 统一模型调用使用原 LayoutPlan 回归合同

Provider 验收 SHALL 维护一份同时覆盖意图元数据和原 LayoutPlan 的固定语料。每个 `/compose` 样本 SHALL 最多产生一次 LLM 调用；模型响应 SHALL 使用同级的 `decision`、`capabilities`、`version` 和 `root` 字段。报告 SHALL 记录统一模型、LayoutPlan Parser、Compiler 和 Renderer 的调用数。

#### Scenario: 宽度比例请求通过统一调用

- **WHEN** 以固定 current Surface 执行“调整第一行计算器和计算历史组件宽度比 2:1”，模型返回 `decision=allow`、启用布局能力和合法原 LayoutPlan
- **THEN** 样本通过，LLM 调用数为 1，LayoutPlan Parser 和 Compiler 各调用 1 次，Renderer 按现有提交合同执行，计划中的权重/比例与请求一致

#### Scenario: 关闭样式请求在元数据阶段被拒绝

- **WHEN** 以固定 current Surface 执行“把页面背景调成蓝色”，模型返回 `decision=reject` 和 `appearance.style`
- **THEN** 最终错误为 `unsupported_capability`，LLM 调用数为 1，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 拒绝响应中的 root 不会被解析

- **WHEN** 模型返回 `decision=reject`、关闭能力和非空 root
- **THEN** 服务端仍在元数据阶段结束请求，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 混合请求整体拒绝

- **WHEN** 用户同时请求合法组件排列和关闭能力
- **THEN** 模型响应包含关闭能力并使用 `decision=reject`，样本不生成部分 Surface，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

### Requirement: 统一调用故障和真实运行结果可审计

离线与真实重放 SHALL 记录语料版本、运行 ID、模型配置摘要、每个样本的统一模型调用数、首失败阶段、错误码、Surface/主题状态和响应耗时。真实请求 SHALL 仅在明确授权、脱敏和预算条件满足时执行；缺少条件 SHALL 标记为 `not_executed`，不得用历史结果替代。

#### Scenario: 统一模型超时阻断下游

- **WHEN** 离线故障注入使统一 LLM 调用超时
- **THEN** runner 断言 `intent_uncertain`、LLM 调用数为 1、LayoutPlan Parser/Compiler/Renderer 调用数为 0、Surface/主题保持不变，并记录首失败阶段为 `llm`

#### Scenario: 真实运行缺少凭据

- **WHEN** 真实重放缺少 Provider 凭据或请求预算
- **THEN** 报告标记 `not_executed` 并写明原因，不把样本计入真实完成数
