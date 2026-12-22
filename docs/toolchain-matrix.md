# Qt 双 GCC 工具链

更新日期：2026-12-21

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

在具备 PowerShell、Docker 和仓库离线缓存时执行 `pwsh ./tools/build-matrix.ps1`，产生 `build-gcc-7.3.0` 与 `build-gcc-9.3.0`。已有工具链镜像的 Bash 等价入口见[启动指南](getting-started.md)。Ubuntu 启动脚本验证构建来源和源码时效性。出现旧构建诊断时先重新构建。

Qt 5.12.8 与相关历史系统依赖已停止常规支持，当前矩阵用于 Demo 兼容性和可复现性。真实存量组件接入前需验证 ABI、生命周期与依赖安全。版本升级由实际兼容和安全需求触发。
