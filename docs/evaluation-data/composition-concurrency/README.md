# 编排并发模拟评测

## S0 同步基线

2026-12-23，使用本机 4 CPU 的单进程 Uvicorn、Python 3.10 和独立本地 HTTP 模拟 Provider。实际工作区的源码（含未提交的市场与手动编辑实现）保存在 S0 的压缩快照及逐文件 SHA-256 清单中。Python 依赖清单、实际 Qt 双 GCC CTest 日志与 Backend 功能回归日志一并保存。真实 Provider 请求为零。

三轮固定矩阵包含 231 次模型编排、27 次恢复编排及预热，所有结果符合 S0 预期；Backend 单元 108/108、集成 45/45，双 GCC 各 17/17。模拟器请求开始/结束独立记录，逐请求调用计数无偏差。48 请求突发时，Provider 同时在途峰值为 40，Backend 线程数峰值为 41，混合业务 p95 达 408 ms；四路慢请求仍可正常完成。持续分段响应超过 3 秒后依然成功，表明同步网络超时为分段读取预算。

后续 A1 以容量 64 的连接池执行相同 48 请求突发，A0 以 4 为初始试验容量。目标是避免共享业务线程被模型等待占用，确认业务接口继续运行，并用相同突发分母单独报告过载。真实远端已开始推理的结束时间无法由本地期限保证。

### 复现

在拥有 Backend 依赖的 Linux Python 环境中执行：

```bash
python scripts/run_composition_concurrency.py --stage S0 --rounds 3 --output /tmp/composition-S0
python scripts/summarize_composition_concurrency.py /tmp/composition-S0
```

运行使用临时 SQLite、回环地址和模拟凭据。原始请求及响应、Provider 事件、进程线程/连接/RSS/CPU ticks、事件循环迟滞及汇总均在 S0/http 中。事件循环采样为测试专用 lifespan 注入，未修改生产代码；S0 内部共享 metrics 无法可靠归属，标记不可用。Provider 事件含模拟远端在客户端超时后继续执行的时间。
