# agent-surface-composition Specification

## Purpose

定义 Agent Service 将自然语言意图安全、确定性地编译为完整目标 SurfaceSpec 的职责边界。

## Requirements

### Requirement: 编排 HTTP 合同
Agent Service SHALL 提供 `POST /compose`，接收用户自然语言指令和当前 Surface 上下文，并返回一个完整且经过校验的目标 SurfaceSpec，或结构化诊断错误。

#### Scenario: 成功编排返回完整目标
- **WHEN** Prompt 与当前 Surface 产生有效编排结果
- **THEN** 响应包含完整的 `main` SurfaceSpec，而不是命令式或局部 UI 变更

### Requirement: LLM 只能输出受限 LayoutPlan
LLM SHALL 接收 Effective Catalog、当前 Surface 与 Capability Policy，并在统一响应中输出意图元数据及只能引用既有业务叶子、申请新的 Catalog 实例以及描述递归 Row/Column 层级与允许布局意图的 LayoutPlan；LLM SHALL NOT 分配最终组件 ID，或生成可执行行为、业务请求、数据绑定和任意样式。

#### Scenario: 新增同类型实例时不由模型分配最终 ID
- **WHEN** 用户要求添加第二个 Calculator
- **THEN** LLM 的 LayoutPlan 表达新增 Calculator 的意图，最终独立 ID 由 Surface Compiler 分配

### Requirement: 不可表达布局返回明确诊断
当用户请求 Grid、跨行列、重叠、wrap、Splitter、Dock 或响应式断点等 SurfaceSpec v0 无法表达的布局时，Agent Service SHALL 在统一意图元数据门控或既有 LayoutPlan Validator 首次确定阶段返回错误码 `unsupported_layout` 和可读诊断，SHALL NOT 生成近似可提交 SurfaceSpec。关闭布局与非布局关闭能力混合时 SHALL 整体返回 `unsupported_capability`。

#### Scenario: Grid 跨列请求不被近似
- **WHEN** 用户要求 CalculationHistory 跨越网格两列
- **THEN** `/compose` 返回 `unsupported_layout`，且 Qt 客户端保留最后一个有效 Surface

### Requirement: Surface Compiler 拥有稳定身份
确定性的 Surface Compiler SHALL 解析既有实例引用、执行 Catalog 多实例规则、为新实例分配 ID、复用符合条件的既有 ID，并生成最终有序 SurfaceSpec 邻接表。

#### Scenario: 未变化内容保留 ID
- **WHEN** LayoutPlan 重排一个逻辑上未变化的 NotePad
- **THEN** Surface Compiler 在新的图位置输出该 NotePad 的既有 ID

### Requirement: Fixture 与 LLM 共用编译链路
LayoutPlan Fixture 与 LLM 生成的 LayoutPlan SHALL 经过同一个 Surface Compiler；每个编译出的 SurfaceSpec SHALL 经过同一个服务端 Validator 后才可返回。

#### Scenario: Fixture 独立验证 Compiler
- **WHEN** LLM 集成不可用
- **THEN** 确定性 LayoutPlan Fixture 仍可验证稳定 ID、同类型多实例、校验及完整 SurfaceSpec 生成

### Requirement: 编排 API 与业务 API 隔离
即使运行在同一个 FastAPI 进程中，编排端点与 SQLite-backed Mock Calculation Business API 也 SHALL 使用相互独立的模块、Router、客户端和数据访问依赖；`/compose` SHALL NOT 导入或调用计算记录数据访问层。

#### Scenario: 编排链路没有计算记录请求权限
- **WHEN** `/compose` 处理任意 Prompt
- **THEN** 它既不生成也不执行 `/api/calculations*` endpoint、HTTP method 或 request body

### Requirement: `/compose` 先校验统一意图元数据再解析原 LayoutPlan

Agent Service SHALL 在一次 LLM 调用中获取原 LayoutPlan 及顶层 `decision`、`capabilities` 元数据。服务端 SHALL 先校验两个元数据字段和 Capability Policy；只有 `decision=allow` 且能力全部启用时，才剥离元数据并进入既有 LayoutPlan Parser、SurfaceCompiler 和后续 Renderer 合同。不得调用独立 Intent Classifier 或进行第二次模型调用。

#### Scenario: 合法宽度比例请求继续既有编排链路

- **WHEN** 用户请求“调整第一行计算器和计算历史组件宽度比 2:1”，统一响应为 `decision=allow`，能力属于启用的布局能力且原 `version/root` plan 合法
- **THEN** `/compose` 提取原 LayoutPlan，进入现有 Parser—Compiler—Validator 链路，返回完整有效 Surface

#### Scenario: 关闭能力在 LayoutPlan 解析前被拒绝

- **WHEN** 统一响应为 `decision=reject`，并包含关闭的 `appearance.style`、`behavior.action`、`code.modify` 或 `data.request`
- **THEN** `/compose` 返回 HTTP 422、`code=unsupported_capability`、`stage=intent`，且 LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 协议外布局保持兼容错误映射

- **WHEN** 统一响应为 `decision=reject`，且 `capabilities` 只包含 Grid、Dock、Splitter、Wrap、Overlay 或 Responsive 能力
- **THEN** `/compose` 返回 HTTP 422、`code=unsupported_layout`、`stage=intent`，且不产生可提交 Surface

### Requirement: 统一响应失败保持页面状态原子性

模型超时、无效元数据、未知能力、决策与策略矛盾或拒绝响应携带任意 root 时，Agent Service SHALL 在 LayoutPlan Parser 前结束请求。合法拒绝响应 SHALL 使用关闭能力错误，忽略 root。允许响应的 `version/root` 若无法通过既有 LayoutPlan 合同，则由既有 Parser 返回 `invalid_layout_plan`，且不得进入 Compiler/Renderer。所有失败均不得提交新的 Surface。

#### Scenario: 统一模型不确定时下游调用为零

- **WHEN** 一次模型调用返回缺失字段、非法能力或 `decision=allow` 但包含关闭能力
- **THEN** `/compose` 返回 `intent_uncertain`、`stage=intent`、`reason=intent.uncertain`、`retryable=true`，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 拒绝响应携带非空 root 时保留关闭能力错误

- **WHEN** 一次模型调用返回合法的 `decision=reject` 和关闭能力，但携带非空 root
- **THEN** `/compose` 按关闭能力返回 `unsupported_capability` 或 `unsupported_layout`，LayoutPlan Parser、Compiler 和 Renderer 调用数均为 0

#### Scenario: 允许响应的非法 LayoutPlan 使用既有错误

- **WHEN** 一次模型调用返回合法的 `decision=allow` 和启用能力，但 `version/root` 无法通过既有 LayoutPlan Schema
- **THEN** `/compose` 返回既有 `invalid_layout_plan` 错误，LayoutPlan Parser 被调用，Compiler 和 Renderer 调用数均为 0
