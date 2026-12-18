## 1. 能力注册表与原 DSL 元数据合同

- [x] 1.1 为 Capability Policy 补充允许能力的稳定操作描述，明确组件增删、选择/调换位置、Row/Column、间距/对齐/权重/宽度比例及关闭能力边界
- [x] 1.2 在原 LayoutPlan 顶层增加 `decision`、`capabilities` 字段，保持 `version/root` 结构不变，并为 allow/reject、未知能力、额外字段和类型错误编写单元测试
- [x] 1.3 更新统一模型 Prompt，保留原 LayoutPlan DSL 说明，补充允许能力、关闭能力、宽度比例和混合请求样例；要求拒绝时 `root={}`
- [x] 1.4 删除独立 IntentClassifier 接口、Fake/Timeout/InvalidJson 分类器、分类器环境变量和分类器专用合同测试

## 2. `/compose` 一次调用和元数据门控

- [x] 2.1 让 LLM Adapter 每次 `/compose` 最多调用一次，并解析同级的 `decision/capabilities/version/root`
- [x] 2.2 在 LayoutPlan Parser 前校验 `decision`、能力白名单和启用状态；非 allow、未知能力或矛盾响应不得解析 root
- [x] 2.3 allow 且能力全部启用时剥离两个元数据字段，复用现有 LayoutPlan Parser、SurfaceCompiler、Validator 和 Renderer
- [x] 2.4 将关闭能力映射为 `unsupported_capability`，纯协议外布局映射为 `unsupported_layout`；两者均保证 Parser、Compiler、Renderer 零调用
- [x] 2.5 将超时、无效 JSON、元数据矛盾、allow 携带关闭能力和允许响应缺少/非法 DSL 映射为 `intent_uncertain` 或既有 LayoutPlan 错误
- [x] 2.6 增加拒绝响应携带非空 root 的测试，确认后端仍不解析、不编译、不渲染

## 3. HostShell 与回归验证

- [x] 3.1 更新 CompositionClient/HostShell 的 `unsupported_capability`、`unsupported_layout` 和 `intent_uncertain` 中文提示，确认失败后页面、业务 QWidget 和宿主主题不变
- [x] 3.2 增加统一调用集成测试：宽度比例、Row/Column、组件增删/位置、样式拒绝、混合请求、组件名称碰撞、未知字段和模型故障
- [x] 3.3 验证“调整第一行计算器和计算历史组件宽度比 2:1”进入 Parser/Compiler，并检查生成 plan 的权重/比例与请求一致

## 4. 单次调用评测与收口

- [x] 4.1 重写版本化回归语料和 fake envelope runner，按允许、拒绝、不确定、表达形态和能力类别统计固定分母
- [x] 4.2 将指标收敛为统一 LLM、LayoutPlan Parser、Compiler、Renderer 调用数及各阶段时延，删除分类器/Provider 分开统计和分类器专用重放
- [x] 4.3 增加脱敏、显式授权、轮换凭据和请求预算检查；缺少条件时报告 `not_executed`
- [x] 4.4 运行 backend unit/integration、现有 PB 回归、Qt CompositionClient/HostShell/Renderer smoke、源码策略检查和 `openspec validate`
- [x] 4.5 以合法布局误拒绝率、关闭能力下游零调用、语义 no-op 和 `intent_uncertain` 率作为启用门槛；记录真实 Provider 是否执行和剩余风险
