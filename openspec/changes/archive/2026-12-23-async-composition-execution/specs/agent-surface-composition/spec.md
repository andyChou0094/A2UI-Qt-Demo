## MODIFIED Requirements

### Requirement: 编排 HTTP 合同
Agent Service SHALL 提供 `POST /compose`，接收用户自然语言指令和当前 Surface 上下文，并返回一个完整且经过校验的目标 SurfaceSpec，或结构化诊断错误。现有请求体、Catalog 摘要检查、成功响应及业务拒绝合同保持兼容。服务端本地编排容量已满时 SHALL 返回 HTTP 429 和结构化错误 `composition_overloaded`，该次请求不产生可提交 Surface，且 Provider 调用为零。Provider 网络错误或模型响应不确定时继续按既有模型失败合同处理。

#### Scenario: 成功编排返回完整目标
- **WHEN** Prompt 与当前 Surface 产生有效编排结果
- **THEN** 响应包含完整的 `main` SurfaceSpec，而不是命令式或局部 UI 变更

#### Scenario: 本地编排资源用满
- **WHEN** 合法编排请求到达时实际在途编排已达到服务端配置的容量上限
- **THEN** `/compose` 在任一既有慢任务完成前即可返回 HTTP 429，响应包含 `error.code=composition_overloaded` 及可读诊断，该请求不进入 Provider、Parser、Compiler 或 Renderer

#### Scenario: Provider 本身返回错误或超时
- **WHEN** 一个已接纳的请求遇到供应商 HTTP 429、5xx、网络超时或无法可靠解析的响应
- **THEN** 仍按既有 HTTP 422 `intent_uncertain` 等适用错误合同返回，不将供应商失败与本地准入过载混淆，不生成可提交 Surface
