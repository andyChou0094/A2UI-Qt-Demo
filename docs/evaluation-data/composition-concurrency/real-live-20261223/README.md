# 真实 Provider 多工作台并发闭环评测

评测日期 2026-12-23。实际模型为 DeepSeek `deepseek-flash`，Provider 总期限 90 秒，编排进程在途上限 4，Qt 等待预算 120 秒。使用冻结 140 条语料中的 40 条不同输入，按历史五组件 legacy profile 生成 Effective Catalog，保留原 Prompt、当前 Surface 和语义 oracle。11 批独立 Qt HostShell 在同一进程内模拟多用户工作台，直接连接同一真实单进程 Uvicorn Backend。用户明确授权最多 32 次实际模型调用，测试 Adapter 硬限制调用预算。Qt 的真实计算 Service 同时运行查询，另有独立健康检查和计算摘要探针。业务数据库、运行配置及 Provider 凭据的私有部分处于临时环境。

## 数据结果

| 指标 | 结果 |
|---|---:|
| 请求总数 / 实际模型调用 / 本地过载 | 40 / 32 / 8 |
| 模型意图 envelope 校验通过 | 32/32 |
| 允许类原模型 LayoutPlan 合法率 | 22/22（100%） |
| 允许类 SurfaceSpec 合法率 | 22/22（100%） |
| 合法 Surface 的真实 Qt 实际应用率 | 22/22（100%） |
| 正确拒绝率 | 10/10（100%） |
| 冻结 oracle 完整通过率 | 29/32（90.63%） |
| 明确布局实际目标满足率 | 16/16（100%） |
| 过载零模型、Parser、Compiler 及 Renderer 调用 | 8/8 |
| Qt 工作台状态保护及终态恢复 | 40/40 |
| 实际在途 Provider 峰值 | 4 |
| Provider 超时、连接错误、5xx 等 | 0 |

PIC-027、PIC-016、PIC-080 的明确布局被模型标为 `ambiguous_layout`，原模型计划均合法且满足结构约束，Qt 实际应用成功，因此仅在冻结类别 oracle 上未通过。PIC-080 属于已有历史边界样本；另两个是本次新发现的类别差异。本次实际接纳的 32 条对应历史真实回包 oracle 为 31/32，历史评测结果独立保留。

### 并发分组

| 同时到达 | 批次数 | 接纳 / 过载 | 合法 DSL / 允许类 | 实际应用 / 合法 DSL | 接纳吞吐（次/s） | Qt 端到端 p50 / p95 / max |
|---:|---:|---:|---:|---:|---:|---|
| 1 | 2 | 2/0 | 1/1 | 1/1 | 0.157 | 6.325 / 11.849 / 11.849 s |
| 2 | 3 | 6/0 | 4/4 | 4/4 | 0.165 | 9.035 / 14.641 / 14.641 s |
| 4 | 4 | 16/0 | 11/11 | 11/11 | 0.342 | 2.713 / 26.110 / 26.110 s |
| 8 | 2 | 8/8 | 6/6 | 6/6 | 0.164 | 3.000 / 44.338 / 44.338 s |

吞吐以各组实际接纳数除以各批 Qt 等待首尾时间的累计值。不同并发组使用不同语料及不同类别比例，样本较小，不能将组间延迟差异全部归因于并发。8 路突发包含一个 44.3 秒的 Provider 长尾；两批均接纳 4 条、过载 4 条。

### 阶段时延及业务可用性

| 指标 | 样本量 | p50 | p95 | max |
|---|---:|---:|---:|---:|
| Provider 网络调用 | 32 | 2.972 s | 26.075 s | 44.286 s |
| Backend HTTP | 32 | 2.996 s | 26.090 s | 44.318 s |
| Qt 端到端接纳请求 | 32 | 3.015 s | 26.110 s | 44.338 s |
| Qt 端到端成功渲染 | 22 | 6.213 s | 26.110 s | 44.338 s |
| Qt Renderer | 22 | 5 ms | 7 ms | 8 ms |
| Qt 过载反馈 | 8 | 51.6 ms | 58.1 ms | 58.1 ms |
| 健康检查 | 574 | 1.92 ms | 3.18 ms | 5.69 ms |
| 计算摘要 | 574 | 1.86 ms | 3.60 ms | 7.80 ms |

两类业务探针均为 574/574 HTTP 200。Backend 峰值 11 个线程、22 个 socket FD、77.8 MiB RSS；约 146 秒采样期消耗 2.91 CPU 秒。Qt 50 ms 定时器在每批均持续触发，最长 44.35 秒批次记录 887 次。所有保留业务 Widget 的对象身份、输入草稿以及失败页面保护检查均通过。

与同一 32 条历史串行真实语料相比，旧 Provider p50/p95/max 为 2.131/14.231/19.277 秒，本次为 2.972/26.075/44.286 秒。Provider 服务的实时负载和历史运行环境可能不同，因此只作为长尾参考。评测覆盖四路接纳与八路突发的小样本边界，证明当前 Demo 在该真实模型工作负载下可保持业务响应和 GUI 连续性。完整生产环境持续吞吐、跨进程多用户及供应商配额仍需另行实测；本轮未采集 Token 用量。结合 S0/A1/A0 的综合收益、性能边界及容量配置建议见[验证与评测报告](../../../verification-and-evaluation.md#综合收益当前瓶颈与容量建议)。

## 原始数据与复现

- `plan.json` 固定输入、并发批次、语义 oracle。
- `provider-events.jsonl` 模型开始与结束、实际在途和请求预算。
- `request-metrics.jsonl` 逐请求模型原始回包、响应模型、调用次数和阶段计时。
- `http-responses.jsonl` 实际 HTTP 请求—响应、SurfaceSpec、错误和值守计时。
- `qt-results.json` 真实 Qt 页面提交、业务状态、终态耗时及 GUI 心跳。
- `business-probes.jsonl`、`resources.jsonl` 独立业务探针、CPU、线程、连接与内存。
- `report.json` 汇总与逐请求冻结 oracle；`comparison.json` p99、分组吞吐与同样本历史配对。
- `source-manifest.json` 实际源文件及 Qt 测试 ELF 摘要，`environment.json` 脱敏配置及完整命令，`offline-smoke.json` 零真实调用的先行演练。

在此前完成的 Linux Backend 依赖和 GCC 9.3.0 工具链环境中，先构建 `a2ui_test_surface_batch_rendering`，使用 `scripts/run_live_composition_concurrency.py` 的 `--offline` 运行零成本预演。实际运行需要明确预算，命令包括：

```bash
python scripts/run_live_composition_concurrency.py --confirm-real-provider --max-real-requests 32   --qt-command "$qt_live_command" --output /tmp/a2ui-live-real
```

其中 Qt 命令及挂载、环境变量详见 `environment.json`。本轮 32 次预算已用完。
