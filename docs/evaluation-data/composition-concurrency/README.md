# 编排并发模拟评测

## S0 同步基线

2026-12-23，使用本机 4 CPU 的单进程 Uvicorn、Python 3.14.2 和独立本地 HTTP 模拟 Provider。实际工作区的源码（含未提交的市场与手动编辑实现）保存在 S0 的压缩快照及逐文件 SHA-256 清单中。Python 依赖清单、实际 Qt 双 GCC CTest 日志与 Backend 功能回归日志一并保存。真实 Provider 请求为零。

三轮固定矩阵包含 231 次模型编排、27 次恢复编排及预热，所有结果符合 S0 预期；Backend 单元 108/108、集成 45/45，双 GCC 各 17/17。模拟器请求开始/结束独立记录，逐请求调用计数无偏差。48 请求突发时，Provider 同时在途峰值为 40，Backend 线程数峰值为 41，混合业务 p95 达 408 ms；四路慢请求仍可正常完成。持续分段响应超过 3 秒后依然成功，表明同步网络超时为分段读取预算。

回滚点为 Git 提交 `2553a01f53f68770935c27d5829dc8f001a62cff`。后续 A1 使用 64 个 HTTP 连接的试验池，A0 采用 4 个在途槽位和连接。

### 复现

请先在独立目录恢复 [S0 源码快照](S0/source.tar.gz) 及对应依赖，再运行下列历史命令。`--stage S0` 只选择实验阶段，不能把当前异步实现还原为同步版本。

```bash
python scripts/run_composition_concurrency.py --stage S0 --rounds 3 --output /tmp/composition-S0
python scripts/summarize_composition_concurrency.py /tmp/composition-S0
```

运行使用临时 SQLite、回环地址和模拟凭据。原始请求及响应、Provider 事件、进程线程/连接/RSS/CPU ticks、事件循环迟滞及汇总均在 S0/http 中。事件循环采样为测试专用 lifespan 注入，未修改生产代码；S0 内部共享 metrics 无法可靠归属，标记不可用。Provider 事件含模拟远端在客户端超时后继续执行的时间。

## A1 与 A0 对照

- A1/http 保存原生异步变更后的完整三轮记录，source.patch 可与 S0 快照恢复该阶段。
- A0/http、A0/final-http 分别保存有限准入初次运行和旧工具链兼容修正后的复验，A0/verified-http 是最终执行链路三轮记录；source-manifest.json 与 source.tar.gz 保存最终源码，request-metrics-check.json 记录请求级校验。
- 各阶段 saturation-backlog128 保存 48 路突发的独立三轮诊断。通过增加模拟 Provider 监听 backlog 从 5 到 128 复现并定位 A1 初测高并发尾部延迟；原负载数据保留。
- A0/lifecycle 为独立容量 1 的真实 HTTP 客户端断开、期限回收及有在途请求时正常关闭实验。Provider 可能在客户端弃等后继续远端推理；本地槽位按实际本地清理释放，故超时场景跨批次远端在途峰值可以超过 4。
- A0 下包含 Backend 全量、Qt 双 GCC、冻结 140 条受控及历史回包、24 条统一合同、9 条监测语料与 Ubuntu 预检证据。监测重放首次 Docker 命令缺少 `A2UI_REPLAY_PROFILE` 转发，HTTP 9/9、Qt 5/9；修正后 9/9，保留首次配置差异。默认端口 8000 已有外部进程，预检使用空闲 18086。

统计使用最邻近秩百分位，单位为秒，事件循环迟滞为毫秒。吞吐使用各轮接纳数除以从批次开始到本批编排终态的累计时间，分母包含该批的所有到达；业务分 API 和方法计算。CPU ticks 由 /proc 采样，线程数含空闲线程。监测告警确认仅在快照存在告警时执行，因此混合业务分母可随模拟状态变化，48 路突发三阶段均为 60 个业务请求。主要对照和结论见[验证与评测报告](../../verification-and-evaluation.md#异步编排与并发模拟验收2026-12-23)。

### 最终复现

```bash
python scripts/run_composition_concurrency.py --stage A0 --capacity 4 --rounds 3 --output /tmp/composition-A0
python scripts/summarize_composition_concurrency.py /tmp/composition-A0
python scripts/run_composition_concurrency.py --stage A0 --capacity 1 --lifecycle-only --output /tmp/composition-lifecycle
python scripts/run_composition_concurrency.py --stage A0 --capacity 4 --scenario saturation --provider-backlog 128 --output /tmp/composition-A0-backlog128
```

从 S0/source.tar.gz 解压到独立目录后，使用最终 runner 复现 S0 的补充诊断；在另一份 S0 快照应用 A1/source.patch 中 Backend 生产代码差异，再以 `--stage A1 --capacity 64` 运行。所有实验使用单进程本地 Uvicorn、临时业务数据库和独立回环 Provider 模拟器。

## 配套专项验收

- [真实 Provider 多工作台闭环](real-live-20261223/) 完成 40 个 Qt 请求、32 次实际模型调用及 8 次过载保护。
- [8/16/32/64 路容量阶梯](capacity-sweep-20261223/) 完成 2160 个 HTTP 请求、240 个 Qt 回调及 64 路同步业务轮询隔离诊断。容量建议见[综合评测结论](../../verification-and-evaluation.md#综合收益当前瓶颈与容量建议)。
