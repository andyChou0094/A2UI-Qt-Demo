# Qt 双 GCC 工具链

## 受控兼容基线

| 项目 | 固定值 |
|---|---|
| Qt | 5.12.8（Core、Widgets、Network、Test） |
| GCC | 7.3.0、9.3.0 |
| C++ | ISO C++14，`__cplusplus=201402L` |
| CMake | 3.16.9 |
| libstdc++ ABI | `_GLIBCXX_USE_CXX11_ABI=1` |
| ICU | 56 |

`cmake/A2uiBuildPolicy.cmake` 约束编译、依赖及链接边界。GCC 基础镜像为 `gcc:7.3.0`、`gcc:9.3.0`。Qt/ICU 使用归档包，图形库来自对应 Linux 基线，离线来源带摘要。两套工具链都需通过编译、链接与 CTest，当前验证数据见[评测报告](verification-and-evaluation.md)。

## 构建与运行

按[启动指南](getting-started.md#1-构建和预检)构建，产物为 `build-gcc-7.3.0` 和 `build-gcc-9.3.0`。容器中仓库挂载到 `/workspace`，已生成的 CTest 文件记录该绝对路径。重跑测试时应使用相同挂载方式，见[复现入口](verification-and-evaluation.md#复现入口)。

Qt 应用入口链接 `a2ui_workspace_window`，由它链接宿主与三个业务模块。测试容器中的 Python 依赖和 Ubuntu 运行环境不同，Backend 全量回归需另用[预检环境](ubuntu-runtime.md#复用预检环境)执行。

矩阵用于复现 Demo 的兼容环境。接入真实组件前需验证目标 ABI、依赖和生命周期，详见[接入认证矩阵](widget-integration-guide.md#5-接入认证矩阵)。
