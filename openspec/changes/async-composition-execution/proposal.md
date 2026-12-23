## Why

当前 Qt 工作台已经具备非阻塞网络交互，Backend 的 `/compose` 仍在线程池中阻塞等待模型响应；随着多个工作台发起编排以及计算、监测等业务同时运行，慢请求可能争用线程和网络资源。项目缺少多客户端、长耗时及实际阻塞场景的可复现对照证据，需要在组件市场与手动布局编辑已验收的基础上验证并发运行能力。

## What Changes

- 在当前 FastAPI Backend 中采用 `asyncio` 和原生异步 HTTP 执行模型请求，复用现有 Provider 配置、单次模型生成、意图门控与确定性编译校验链路。
- 为编排设置可配置的有限实际在途容量及明确超时，容量占满时向工作台返回可读的繁忙反馈。维持 `POST /compose` 的直接请求—响应模式及现有 Qt 网络回调，复用 WorkspaceController 的请求归属、布局版本保护和同工作台操作互斥。
- 保持计算、监测、组件市场与文档操作的既有业务合同，隔离耗时同步操作对事件循环的影响，并保证并发请求的布局与必要测量数据正确归属。
- 建立使用独立本地模拟 Provider、固定语料、慢响应/故障注入、混合业务负载和 Qt 交互的并发测试。先保存同步实现基线，再用相同负载复验异步实现，记录资源、吞吐、延迟、失败及界面连续性证据。
- MVP 范围包括原生异步等待和有限并发控制；独立任务 API、任务持久化、复杂队列调度、MQ 及完整审计系统作为后续扩展评估。用户认证、会话和布局收藏独立立项。

## Capabilities

### New Capabilities

- `composition-concurrency`: 编排网络等待异步化、并发资源与超时保护、业务运行隔离及可复现的混合负载模拟验收。

### Modified Capabilities

- `agent-surface-composition`: `/compose` 新增本地编排容量耗尽的结构化过载响应，正常结果与现有模型失败及业务拒绝合同继续兼容。
- `host-ui-presentation`: 工作台在慢编排期间保持业务操作可用，新增本地过载中文提示及操作恢复行为。

## Impact

- Backend 主要涉及 `backend/agent_service/`、`backend/demo_app.py` 的异步 HTTP Adapter、应用生命周期、并发准入及请求级测量；使用当前依赖中的 `httpx2.AsyncClient`。
- Qt 主要涉及 HostShell 的过载反馈、既有 CompositionClient/WorkspaceController 交互验证；保留 Qt 5.12.8、C++14 及双 GCC 构建合同。
- 测试与工具涉及现有 Backend、Qt 合同用例、Provider/回归 runner 和一套独立的并发模拟及报告入口，原冻结语料、历史真实 Provider 评分与业务数据库均有独立生命周期。
- 评测完成后依据测量结果更新异步配置建议、开发状态、技术架构和验证报告，并按 OpenSpec 流程同步主规格。
