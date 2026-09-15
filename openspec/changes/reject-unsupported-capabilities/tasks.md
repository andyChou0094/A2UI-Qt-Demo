## 1. 能力策略合同

- [ ] 1.1 为能力策略的有效加载、版本错误、未知字段、重复能力和必要能力缺失编写后端单元测试
- [ ] 1.2 在 `shared/protocol/` 增加版本 `0.1` 的封闭能力策略，并实现启动时加载、校验和只读快照
- [ ] 1.3 运行能力策略定向单元测试，确认有效策略通过且所有损坏策略均失败关闭

## 2. Intent Guard

- [ ] 2.1 为样式、Action、代码、数据请求和协议外布局的直接表达，以及样式同义表达编写 Intent Guard 单元测试
- [ ] 2.2 为否定表达、支持与关闭能力混合、合法组件名称碰撞、Prompt injection 和无法确定的表达编写单元测试
- [ ] 2.3 实现无 I/O 的三态 Intent Guard，使用“正向动作 + 能力对象”、最小否定作用域和 Effective Catalog 名称消歧返回稳定能力类别
- [ ] 2.4 运行 Intent Guard 定向冒烟，确认 `PB-048` 和混合意图被拒绝、否定与名称碰撞不误拒绝、未知表达不被猜测处理

## 3. `/compose` 前置能力门禁

- [ ] 3.1 扩展 `/compose` 集成测试，断言 `PB-048` 返回 HTTP 422、`unsupported_capability`、`stage=intent`、`reason=appearance.style`、`retryable=false`，且 Provider 与 Compiler 调用数均为 0
- [ ] 3.2 增加纯协议外布局及“协议外布局 + 非布局关闭能力”测试，分别固定 `unsupported_layout` 兼容映射和 `unsupported_capability` 混合意图映射
- [ ] 3.3 在 Agent Service 应用状态中加载能力策略，并在 LLM Adapter 之前接入 Intent Guard 和兼容的结构化错误响应
- [ ] 3.4 运行 `/compose` 定向集成冒烟，确认关闭能力不产生 Surface、合法 Row/Column 请求仍沿用现有 Provider—Compiler—Validator 链路

## 4. Qt 诊断与页面保护

- [ ] 4.1 为 CompositionClient/HostShell 增加 `unsupported_capability` 测试，断言非 2xx 响应不调用 Renderer、活动 Surface 和业务 QWidget 状态保持不变
- [ ] 4.2 增加“能力错误后再次合法编排成功”的 HostShell 测试，断言按钮和文档操作恢复可用
- [ ] 4.3 实现 `unsupported_capability` 中文诊断映射，明确样式、行为、代码或数据能力暂不支持且界面未更改，不修改 Renderer 和宿主主题
- [ ] 4.4 运行 Qt CompositionClient、HostShell 和 Renderer 定向冒烟，确认失败不提交且后续合法请求可恢复

## 5. PB-048 v2 最小回归

- [ ] 5.1 在 `shared/evaluation/` 增加独立 v2 最小回归数据，记录 `PB-048` 的稳定错误、禁止调用和 Surface/主题不变 oracle，不修改 v1 历史语料
- [ ] 5.2 扩展离线 runner 或其单元测试以校验 v2 回归的封闭字段、Provider/Compiler/Renderer 调用约束和状态断言
- [ ] 5.3 运行 v2 回归定向冒烟，确认任何 Provider 调用、Surface 产出或 Renderer 应用都会使测试失败

## 6. 完整回归与文档收口

- [ ] 6.1 运行全部 backend unit 和 integration 测试，确保新增用例全部通过且现有编排、Surface 文档及 Calculation API 无回归
- [ ] 6.2 在受控 Ubuntu 环境运行 GCC 7.3.0 与 9.3.0 的完整 frontend CTest，并在任一失败时停止交付
- [ ] 6.3 运行 `scripts/check_source_policy.py`；因 HostShell 文案发生变化，追加单窗口 UI smoke 和 100%/125%/150% 缩放检查
- [ ] 6.4 根据实际实现与测试结果更新技术架构和验证报告中最匹配的既有章节，记录新行为、实际测试分母和剩余 `unknown` 风险，不重复扩写 README
- [ ] 6.5 运行 `openspec validate reject-unsupported-capabilities` 并复核变更只包含能力边界 MVP，不包含 PlanningOutcome、并发、缓存、重试、熔断或真实组件改造
