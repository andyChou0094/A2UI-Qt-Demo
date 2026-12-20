## Why

已归档的 [expand-provider-intent-coverage](../archive/2026-12-21-expand-provider-intent-coverage/) 首轮真实 Provider 与 Qt 验收完成 140 条请求，138 条通过。两条明确布局因模型输出格式错误失败，另有一条模糊请求因非法 gap 属性使用空布局备用，原 5.3 的根因修正与复验需要独立完成。

## What Changes

- 针对 PIC-028、PIC-038、PIC-123 的实际输出，完善统一 Prompt 中独立的意图元数据字段、layout/existing/new 节点职责与受控属性取值，并保留实际失败响应的定向回归。
- 将现有 DeepSeek 模型配置迁移为官方当前名称 `deepseek-flash`（DeepSeek V4.1 Flash 1214）。沿用本地 Provider 配置文件、现有 endpoint 和 API Key；明确记录请求模型与 Provider 实际返回的模型标识。旧名称 `deepseek-v4-flash` 已被官方兼容转接，因此模型名变化本身不能证明模型能力变化。[DeepSeek 更新日志](https://api-docs.deepseek.com/updates/)
- **BREAKING**：已确认模糊请求的原始计划非法且当前 Surface 没有业务组件时，空布局备用无法提供可用编排结果，按既有失败合同保留页面并提示用户重试。非空合法当前布局继续允许明确标识的受控备用。
- 完成定向离线故障回归和双 GCC/Qt 门禁，在明确授权预算内执行独立的真实复验。全局 Prompt 与模型配置变更需重放原 140 条冻结语料，比较通过率、模型原计划合法率、备用率、拒绝安全性、Qt 状态和延迟，保留原报告与新运行 ID。

## Capabilities

### New Capabilities

无。

### Modified Capabilities

- `semantic-intent-classification`：明确交换字段独立枚举、节点类型与属性取值的模型输出指引。
- `agent-surface-composition`：限定空业务布局的备用成功边界，保持单次模型调用和严格 DSL 校验。
- `host-ui-presentation`：空布局兜底失败时提示尚未生成可用布局，保持页面和操作状态。
- `provider-runtime-acceptance`：配置当前 DeepSeek 模型、审计请求及实际响应模型标识、执行冻结语料复验及有用布局证据统计。

## Impact

- Backend：`backend/agent_service/llm_adapter.py`、`router.py`、既有 LayoutPlan/SurfaceSpec Validator、请求级 metrics 与回归测试。
- Provider：`config/provider.local.env`（本机 Git 忽略）与 `config/provider.local.env.example` 的模型配置，复用现有 Chat Completions 和 JSON 模式。
- Frontend：复用 CompositionClient、HostShell 的错误保护与提示路径，增加针对空布局的 Qt 回归。
- Evaluation：复用统一 runner、既有 corpus/oracle 和真实 Qt 重放，新增独立复验报告。原 138/140 报告和语料为基线。
- Docs：同步技术架构、README、开发状态与评测报告中的实际模型、问题处置及新运行证据。
