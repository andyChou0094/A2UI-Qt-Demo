# Ubuntu 运行细节

首次运行见[启动指南](getting-started.md)。本文说明配置、环境和维护边界。

## 运行模型

`scripts/start_ubuntu_demo.sh` 消费受控 GCC/Qt 构建，优先发现 `build-gcc-9.3.0`、`build-gcc-7.3.0`，也可通过 `--build-dir` 指定合格构建目录。启动前检查编译器证明、ELF、源码与资源时间、图形环境及依赖。随后准备或复用 Qt/ICU 缓存和 Linux venv，启动回环 FastAPI，等待 `/health` 后设置 xcb 环境并打开 WorkspaceWindow，由它管理当前 HostShell。构建和兼容基线见[工具链矩阵](toolchain-matrix.md)。

## Provider 本地配置

执行 `scripts/configure_demo_provider.sh` 创建私有 `config/provider.local.env`（权限 0600，Git 忽略）。实际配置文件由白名单数据解析器读取。

| 变量 | 示例/含义 |
|---|---|
| `A2UI_LLM_ENDPOINT` | `https://api.deepseek.com/chat/completions` |
| `A2UI_LLM_MODEL` | `deepseek-flash` |
| `A2UI_LLM_API_KEY` | 私有 Key |
| `A2UI_LLM_TIMEOUT_SECONDS` | Provider 网络总期限默认 90 秒 |
| `A2UI_COMPOSITION_TIMEOUT_MS` | Qt 编排默认 120000 毫秒，应大于 Provider 时间换算值 |
| `A2UI_COMPOSITION_MAX_IN_FLIGHT` | 进程环境专用正整数，默认 4。该值同时控制在途编排量和连接池上限 |

配置优先级依次为进程环境、私有文件和[示例文件](../config/provider.local.env.example)中的非敏感默认值。可用 `A2UI_PROVIDER_CONFIG` 指定私有文件。`A2UI_LLM_API_KEY` 优先于兼容变量 `deepseek_api`。不要把真实密钥写入示例文件、布局或诊断。

容量单独通过进程环境设置，例如 `A2UI_COMPOSITION_MAX_IN_FLIGHT=4 scripts/start_ubuntu_demo.sh`。容量占满返回 HTTP 429 `composition_overloaded`，用户可稍后重试。超时配置须为正整数，Qt 预算必须长于 Provider 总期限。默认值的测试依据见[容量建议](verification-and-evaluation.md#综合收益当前瓶颈与容量建议)。

## XDG 缓存、业务数据和进程

| 位置（`a2ui-qt-demo` 子目录） | 用途 |
|---|---|
| `${XDG_CACHE_HOME:-$HOME/.cache}` | Qt/ICU 运行库、Linux venv |
| `${XDG_DATA_HOME:-$HOME/.local/share}` | `calculations.sqlite3`、`workspace.sqlite3` |
| `${XDG_STATE_HOME:-$HOME/.local/state}` | 后端日志、PID、运行状态 |

Qt/ICU 缓存键使用来源归档摘要，venv 使用 Python 版本与 requirements 摘要。失配时构建临时缓存并原子替换。依赖损坏可只失效相应 `runtime/qt-5.12.8-icu-56-*` 或 `python/py-*-req-*` 派生子目录，保留仓库离线归档和业务数据库。

通过启动脚本运行时，端口默认为 `127.0.0.1:8000`，可用 `--port` 指定其他空闲端口。脚本记录 PID 和 `/proc` 启动标识，退出仅终止身份匹配的自有进程并验证端口释放。

### 复用预检环境

在仓库根目录打开 Bash，执行下列命令获得与启动脚本一致的 Linux Python。后续命令在同一终端执行。仓库内的 Windows `.venv` 不参与 Ubuntu 启动。若设置了 `A2UI_SKIP_VENV_PREPARE=1`，需提前在指定解释器安装 [Backend 依赖](../backend/requirements.txt)。

```bash
scripts/start_ubuntu_demo.sh --preflight-only
python_bin="${A2UI_PYTHON:-python3}"
py_version="$("$python_bin" -c 'import sys; print("{}.{}".format(*sys.version_info[:2]))')"
requirements_digest="$(sha256sum backend/requirements.txt | cut -c1-20)"
workspace_python="${XDG_CACHE_HOME:-$HOME/.cache}/a2ui-qt-demo/python/py-${py_version}-req-${requirements_digest}/bin/python"
if [ "${A2UI_SKIP_VENV_PREPARE:-0}" = 1 ]; then workspace_python="$python_bin"; fi
"$workspace_python" scripts/generate_widget_assets.py --check
```

执行 Qt 测试时，在仓库根目录按启动脚本的归档摘要定位运行库。若已指定 `A2UI_RUNTIME_ROOT` 则沿用该目录。

```bash
runtime_root="${A2UI_RUNTIME_ROOT:-}"
if [ -z "$runtime_root" ]; then
    archive_dir="$PWD/.cache/qt-archives"
    digest="$(sha256sum "$archive_dir/qtbase-Linux-RHEL_7_4-GCC-Linux-RHEL_7_4-X86_64.7z" \
        "$archive_dir/icu-linux-Rhel7.2-x64.7z" | sha256sum | cut -c1-20)"
    runtime_root="${XDG_CACHE_HOME:-$HOME/.cache}/a2ui-qt-demo/runtime/qt-5.12.8-icu-56-$digest/5.12.8/gcc_64"
fi
test -s "$runtime_root/plugins/platforms/libqoffscreen.so" && echo "$runtime_root"
```

### 本地账号与个人数据

右上角自助注册要求账号唯一，长度 1–128 个字符，首尾无空白。密码为 8–1024 个字符，两次输入相同。注册成功即登录。也可用[预检环境](#复用预检环境)中的解释器初始化测试账号，已存在的账号保留原密码。

```bash
"$workspace_python" scripts/initialize_workspace_user.py alice
"$workspace_python" scripts/initialize_workspace_user.py bob
```

| 变量 | 默认值与行为 |
|---|---|
| `A2UI_WORKSPACE_DB_PATH` | `${XDG_DATA_HOME:-$HOME/.local/share}/a2ui-qt-demo/workspace.sqlite3`，独立个人数据文件，初始化与 Backend 应使用同一路径 |
| `A2UI_WORKSPACE_TOKEN_TTL_SECONDS` | 28800 秒（8 小时），取 1–31536000 的整数 |

个人数据库首次运行时自动建表，密码以 Argon2id 哈希保存；会话、轮次和个人布局收藏都保存在该库。重启 Backend 后内存凭证失效，重新登录可继续已保存会话和收藏。收藏与源会话独立，应用收藏不会创建会话或追加历史。账号仅隔离个人数据，计算库和进程内监测数据由各工作台共享。

## 维护与接口回环

启动工作台后，在第二个终端从仓库根目录执行以下命令。示例使用默认端口，从运行中的 Backend 取得当前配置的默认布局。导入和导出接口只校验并返回数据，不会改变桌面窗口。

```bash
base=http://127.0.0.1:8000
work="$(mktemp -d)"
curl -fsS "$base/health"
curl -fsS "$base/surface/default" | python3 -c 'import json,sys; json.dump(json.load(sys.stdin)["surface"],sys.stdout)' > "$work/layout.json"
curl -fsS -H 'Content-Type: application/json' --data-binary @"$work/layout.json" "$base/surface/import"
curl -fsS -H 'Content-Type: application/json' --data-binary @"$work/layout.json" "$base/surface/export" -o "$work/export.json"
```

### 界面与会话冒烟

使用[预检环境](#复用预检环境)中的 `workspace_python` 和 `runtime_root`。以下测试按需选择。会话测试启动独立临时数据库和受控 Provider，无需准备个人账号；覆盖注册登录、登录失败重试、编排终止、重启恢复、非法与失效快照、收藏的创建/隔离/查询/删除和源会话删除后的复用，并在 900×700 窗口按 100%、125%、150% 缩放生成布局编辑、监测联动、历史预览与收藏预览截图。截图只证明确有画面输出，还需检查可读性、操作区分与滚动可达性。

```bash
out="$(mktemp -d)"
scripts/run_ui_smoke.sh build-gcc-9.3.0 "$runtime_root" "$out/guest"
"$workspace_python" scripts/run_widget_profile_smoke.py \
  --qt build-gcc-9.3.0/frontend/app/a2ui_qt_demo --runtime "$runtime_root" --output "$out/profiles"
"$workspace_python" scripts/run_workspace_session_smoke.py \
  --qt build-gcc-9.3.0/tests/a2ui_test_workspace_window --runtime "$runtime_root" --output "$out/sessions"
```

启动预检与进程清理分别由 `tests/runtime/test_start_ubuntu_demo.sh` 和 `tests/runtime/test_runtime_lifecycle.sh` 覆盖。其余回归与离线评测命令见[复现入口](verification-and-evaluation.md#复现入口)。

## 进阶排查

- `libqxcb.so` 或动态库缺失：核查受控归档，失效对应 runtime cache 后重试。
- venv 准备失败：提供 `python3-venv` 或可用的 uv/pip 缓存。
- `/health` 未就绪：检查 XDG state 下 `backend.log` 的首个错误。
- 图形连接失败：检查 DISPLAY、XWayland 与 Qt xcb 依赖。端口或构建冲突按[启动指南](getting-started.md#5-常见故障)处理。
