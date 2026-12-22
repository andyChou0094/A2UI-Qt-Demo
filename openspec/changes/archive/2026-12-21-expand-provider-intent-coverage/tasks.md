## 1. 扩充并冻结真实 Provider 语料

- [x] 1.1 梳理 `provider-baseline-v1` 原 50 条及 `composition-regressions-v1` 中 17 条 realEligible 样本，按实际意图重新分类、保留全部来源 ID 与 fixture，明确哪些旧样本只要求合规布局
- [x] 1.2 建立 `provider-intent-coverage-v1.json`，编写真实自然语言样本至固定 140 条（明确合法 60、能力越界 25、未注册组件 15、模糊编排 25、闲聊 15），覆盖原 `PB-048` 与多类个人输入风格，采用不同初始布局/多实例上下文
- [x] 1.3 为每条样本定义类别对应的可执行 oracle，明确类验证语义与稳定 ID，拒绝类验证分类及下游调用，模糊类仅验证合法 DSL 和 Qt 渲染；记录样本来源、styleTags、fixture 与允许的提示
- [x] 1.4 增加语料 Schema/完整性检查，核对五类固定分母、非理想表达覆盖、唯一 ID、历史来源、冻结摘要、脱敏及 oracle；保持历史语料和历史审计文件不变

## 2. 统一模型意图分类和 Backend 策略

- [x] 2.1 更新统一 Prompt 和 `composition-response-v0` Schema，增加 `intentKind` 的五种受控枚举及类别样例，覆盖否定、混合关闭能力、组件名称、模糊指代、未注册组件和闲聊；保持单次 LLM 和原 LayoutPlan DSL
- [x] 2.2 迁移元数据校验、现有 Adapter 和确定性回归 fixture，测试非法类别、字段、能力/决策矛盾与拒绝携带 root 均不会进入非法编排链路
- [x] 2.3 在 `/compose` 按类别分别返回允许计划、关闭能力错误、`unknown_component`、`non_layout_request`，验证拒绝根节点忽略、Parser/Compiler/Renderer 零调用和已有错误码兼容
- [x] 2.4 对已验证的 `ambiguous_layout` 优先编译模型计划，添加固定成功通知及可渲染检查，测试不因位置或指代歧义拒绝
- [x] 2.5 实现模糊允许计划非法时从已验证 current Surface 生成确定性备用 LayoutPlan，使用既有 Parser/Compiler/Validator，保持业务 ID 与状态，记录首失败及备用调用并返回 `ambiguous_layout_fallback`
- [x] 2.6 覆盖明确允许非法 DSL、未知组件类型、模型超时/无效 JSON、备用计划失败和 Compiler/Validator 异常的统一最终兜底，保证无未验证 Surface 提交、无第二次 LLM 调用

## 3. CompositionClient 和 HostShell 提示及状态保护

- [x] 3.1 扩展 CompositionClient 封闭成功响应合同以兼容原 `surface` 和稳定 `notice.code`，拒绝非法通知或无效响应，保留真实 Qt Renderer 校验和原子提交
- [x] 3.2 实现 HostShell 对未注册组件、闲聊、模糊编排、备用布局及非法 DSL 的中文交互提示，保留稳定错误码、原页面和业务状态
- [x] 3.3 新增 Qt 回归验证模糊/备用合法结果可正常提交、拒绝或最终失败时 Surface/主题/业务 QWidget 不变、所有操作按钮恢复并可继续合法编排

## 4. 评测 runner 与离线门禁

- [x] 4.1 扩展现有统一回归 runner 读取新语料，按五类 oracle 判断实际结构、拒绝、模型 DSL 合同、备用及可渲染状态，保留固定分母，不用主观模型评分代替可执行判定
- [x] 4.2 复用 Qt 批量测试入口增加实际 HTTP 结果 replay 模式，使用真实 CompositionClient/HostShell/Validator/Renderer 和已注册 Demo Widget 工厂，对样本逐条执行并输出按 ID 关联的渲染、下游调用、页面/状态保留结果
- [x] 4.3 将真实或模拟 `/compose` 响应、模型与 Qt 结果汇总为同一审计报告，批量关联真实样本，记录各类完成/通过/失败、首失败阶段、调用数、时延、模型 DSL 合法率与备用率，验证部分运行仍保留固定分母
- [x] 4.4 为五类请求、语言形式、非法 JSON/DSL、关闭能力混合、精确与模糊 oracle、备用及最终失效增加离线 fake 测试；验证真实入口的授权、Provider 配置、预算与脱敏门禁
- [x] 4.5 运行 backend 全量 unit/integration，历史 `PB-048` 和统一合同回归，两套 GCC 7.3.0/9.3.0 Qt frontend CTest、CompositionClient/HostShell/Renderer 冒烟、缩放与源码策略检查、`openspec validate --strict`，确保离线门禁通过

## 5. 全量真实运行与评测记录

- [x] 5.1 按冻结语料和当前 Provider 配置确认脱敏、可用配置及完整 140 次请求预算，实际串行发起全部 140 条真实 `/compose` 请求，禁止使用 fake 或历史结果替代；保留逐样本状态和真实调用耗时
- [x] 5.2 使用本轮实际 HTTP 回包逐条重放 Qt 业务工厂与 Renderer，完成成功候选的真实渲染验证及拒绝状态检查，汇总五类结果、模糊可渲染率、备用使用量、关闭能力下游零调用、明确语义 no-op、失败阶段与延迟
- 5.3（迁移，尚未实施）：根据真实测试失败定位意图、Prompt、元数据、DSL、编译和前台渲染问题，完成对应最小代码调整与定向离线回归，并在确认额外请求预算后真实复验失败及受影响样本；若修正影响全量合同则重跑固定全量语料，保留各次版本和运行 ID。按 2026-12-21 的拆分决定转入 [`improve-provider-output-reliability`](../2026-12-21-improve-provider-output-reliability/)。
- [x] 5.4 写入实际可核查的最终真实验收报告，区分通过、失败、未执行及备用结果，明确是否满足五类 oracle、安全约束和固定分母；预算/Provider 阻塞时保留未执行任务及原因，不能宣称真实验收已通过
- [x] 5.5 同步 README、技术架构、验证与评测报告和开发状态中的重要改动、真实样本分组、失败处理、语义/渲染测试证据和剩余风险，保持历史审计独立

首轮真实运行 `intent-real-20261218T144230Z` 完成 140/140，oracle 通过 138/140。详见[真实验收报告](../../../../docs/provider-intent-coverage-v1-real-results.json)及[真实问题与处置](../../../../docs/verification-and-evaluation.md#eval-04统一模型输出字段和布局属性错误)。已定位两条明确类格式错误及一条模糊属性错误，原 5.3 的修正及复验任务已迁移至独立 change `improve-provider-output-reliability`，本 change 以首轮实现与首轮实测证据作为归档边界。总体启用门槛尚未通过。
