# Ubuntu 运行细节

更新日期：2026-12-23

首次运行见[启动指南](getting-started.md)。本文说明配置、环境和维护边界。

## 运行模型

`scripts/start_ubuntu_demo.sh` 消费受控 GCC/Qt 构建，优先发现 `build-gcc-9.3.0`、`build-gcc-7.3.0`，也可通过 `--build-dir` 指定合格构建目录。启动前检查编译器证明、ELF、源码与资源时间、图形环境及依赖。随后准备或复用 Qt/ICU 缓存和 Linux venv，启动回环 FastAPI，等待 `/health` 后设置 xcb 环境并打开唯一 HostShell。构建和兼容基线见[工具链矩阵](toolchain-matrix.md)。

## Provider 本地配置

执行 `scripts/configure_demo_provider.sh` 创建私有 `config/provider.local.env`（权限 0600，Git 忽略）。实际配置文件由白名单数据解析器读取。

| 变量 | 示例/含义 |
|---|---|
| `A2UI_LLM_ENDPOINT` | `https://api.deepseek.com/chat/completions` |
| `A2UI_LLM_MODEL` | `deepseek-flash` |
| `A2UI_LLM_API_KEY` | 私有 Key |
| `A2UI_LLM_TIMEOUT_SECONDS` | Provider 网络总期限默认 90 秒 |
| `A2UI_COMPOSITION_TIMEOUT_MS` | Qt 编排默认 120000 毫秒，应大于 Provider 时间换算值 |
| `A2UI_COMPOSITION_MAX_IN_FLIGHT` | 进程环境专用正整数，默认 4；同时执行的编排容量和连接池上限 |

配置优先级为进程环境（`A2UI_LLM_API_KEY` 优先于兼容的 `deepseek_api`）、私有文件（可用 `A2UI_PROVIDER_CONFIG` 指定）、[示例非敏感参数](../config/provider.local.env.example)。Backend、启动脚本和验收 runner 复用同一配置。私有文件须为普通文件且权限足够严格，Key 仅进后端或验收进程的请求鉴权。编排容量独立于 Provider 私有文件，通过进程环境设置。例如 `A2UI_COMPOSITION_MAX_IN_FLIGHT=4 scripts/start_ubuntu_demo.sh`。默认 4 已通过本地模拟及真实 Provider 并发闭环验证；扩容前依据供应商额度与同语料压测结果决定参数，详见[容量建议](verification-and-evaluation.md#综合收益当前瓶颈与容量建议)。容量占满的工作台可稍后重试；Qt 断开后，服务端在取消或总期限内清理资源。

## XDG 缓存、业务数据和进程

| 位置（`a2ui-qt-demo` 子目录） | 用途 |
|---|---|
| `${XDG_CACHE_HOME:-$HOME/.cache}` | Qt/ICU 运行库、Linux venv |
| `${XDG_DATA_HOME:-$HOME/.local/share}` | `calculations.sqlite3` |
| `${XDG_STATE_HOME:-$HOME/.local/state}` | 后端日志、PID、运行状态 |

Qt/ICU 缓存键使用来源归档摘要，venv 使用 Python 版本与 requirements 摘要。失配时构建临时缓存并原子替换。依赖损坏可只失效相应 `runtime/qt-5.12.8-icu-56-*` 或 `python/py-*-req-*` 派生子目录，保留仓库离线归档和业务数据库。

启动前端口必须空闲。脚本记录 PID 和 `/proc` 启动标识，退出仅终止身份匹配的自有进程并验证端口释放。

## 维护与接口回环

```bash
curl --fail http://127.0.0.1:8000/surface/default
curl --fail -H 'Content-Type: application/json' \
  --data-binary @shared/default-surface.json http://127.0.0.1:8000/surface/import
curl --fail -H 'Content-Type: application/json' \
  --data-binary @shared/default-surface.json http://127.0.0.1:8000/surface/export \
  --output surface-main.json
```

本地运行回归及 Qt 缩放冒烟采用以下命令。

```bash
scripts/run_ubuntu_regression.sh build-gcc-9.3.0
scripts/run_ui_smoke.sh build-gcc-9.3.0 /path/to/qt-5.12.8/gcc_64
tests/runtime/test_start_ubuntu_demo.sh
tests/runtime/test_runtime_lifecycle.sh
```

Provider 与合同评测命令集中于[验证与评测报告](verification-and-evaluation.md)。

## 进阶排查

- `libqxcb.so` 或动态库缺失：核查受控归档，失效对应 runtime cache 后重试。
- venv 准备失败：提供 `python3-venv` 或可用的 uv/pip 缓存。
- `/health` 未就绪：检查 XDG state 下 `backend.log` 的首个错误。
- 图形连接失败：检查 DISPLAY、XWayland 与 Qt xcb 依赖。端口或构建冲突按[启动指南](getting-started.md#5-常见故障)处理。
