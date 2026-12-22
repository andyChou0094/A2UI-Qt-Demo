## MODIFIED Requirements

### Requirement: Provider 使用本地配置合同
应用、Ubuntu 启动入口及验收 runner SHALL 复用 `config/provider.local.env` 中的 endpoint、模型、API Key 和超时配置。
可通过 `A2UI_PROVIDER_CONFIG` 选择其他本地配置文件。仓库中的 `config/provider.local.env.example` 仅提供可编辑的非敏感默认参数。
进程环境中的同名变量 SHALL 优先于文件配置；`deepseek_api` 作为兼容的密钥环境变量，在未指定 `A2UI_LLM_API_KEY` 时生效。

#### Scenario: 配置完整
- **WHEN** 本地配置的 endpoint、模型及密钥有效
- **THEN** 应用和验收 runner 使用同一配置执行当前 Provider 请求，保留既有受限 LayoutPlan 适配器与编译链路

#### Scenario: 配置缺失
- **WHEN** Provider 缺少可用配置或凭据
- **THEN** 验收在真实调用前给出配置说明，不把该次运行记为通过

#### Scenario: 当前 DeepSeek 模型通过本地配置迁移

- **WHEN** 以现有 DeepSeek 账号实施本轮优化
- **THEN** 默认示例与本机有效配置的模型字段 SHALL 使用官方当前调用名 `deepseek-flash`，沿用现有 endpoint、API Key、配置权限、超时及进程覆盖规则；正常请求继续使用原 Chat Completions JSON 输出和封闭编排合同。其他 Provider 的显式配置保持有效


## ADDED Requirements

### Requirement: Provider 模型身份和首轮问题修正可复验

修正验收 SHALL 保留首轮 `intent-real-20261218T144230Z` 的 140 条样本、冻结 oracle、摘要和原始审计。新运行 SHALL 记录请求模型名、响应中的 Provider 模型标识（若实际回包提供）、配置与 Prompt/代码摘要、请求中的 temperature、thinking 与 reasoning_effort 设置状态及运行 ID；缺少响应版本时记录为未提供，不推测确切 checkpoint。模型别名兼容转接及默认思考模式的官方记录可作为运行解释，单独变更模型名称不能作为模型效果已经提升的证据。

全局 Prompt 或模型配置变化 SHALL 在完成离线门禁和确认额外预算后重新执行原 140 条真实串行样本并通过实际 Qt 重放判定。首轮三个问题 PIC-028、PIC-038、PIC-123 SHALL 单独复核实际原模型计划的合同合法性和 Qt 结果，其中 PIC-123 的原模型合法目标应包含其明确请求的 Calculator；受控空布局失败或非空备用 SHALL 分别统计，不能计为该问题已获得原模型合法输出。

#### Scenario: 原始失败注入保持受控

- **WHEN** 以原始审计中的三个不合法模型响应运行定向 fake 回归
- **THEN** PIC-028 和 PIC-038 继续在原阶段拒绝，PIC-123 在空业务起始 fixture 中返回既有错误且跳过空布局备用；三者均保护 Qt 页面并仅执行一次 LLM

#### Scenario: 复验使用当前模型和原冻结 oracle

- **WHEN** 使用改进 Prompt、当前 DeepSeek 模型配置与明确授权的预算执行完整复验
- **THEN** 报告独立记录 140 条实际结果，分组分母保持 60/25/15/25/15，同时报告三条针对性问题的原模型输出合法性、模型类别差异、备用成功/跳过、正确拒绝与下游零调用、Qt 状态、延迟及相对于原 138/140 的差异

#### Scenario: 实际模型版本未由 API 返回

- **WHEN** Provider 只返回模型别名或省略确切模型版本
- **THEN** 报告保留实际请求及响应可确认的标识，记录未知版本，并说明官方路由信息；不把别名切换归因于模型能力变化

#### Scenario: 复验未达启用门槛

- **WHEN** 存在真实失败、未执行、拒绝类错误放行或 Qt 状态保护失败
- **THEN** 报告保持固定分母并记录剩余问题，未完成的实际复验不得标记为通过；历史报告保持独立
