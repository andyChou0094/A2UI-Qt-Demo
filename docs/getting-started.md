# Ubuntu 启动指南

更新日期：2026-12-23

## 1. 构建和预检

在 Ubuntu 图形桌面终端进入仓库目录并执行预检。

```bash
cd ~/桌面/A2UI-Qt-Demo
scripts/start_ubuntu_demo.sh --preflight-only
```

若预检通过，进入下一节。若缺少合格 ELF 或构建早于当前前端源码/资源，使用[双 GCC 工具链](toolchain-matrix.md)构建并执行测试。

```bash
pwsh ./tools/build-matrix.ps1
scripts/start_ubuntu_demo.sh --preflight-only
```

已具备两套镜像时也可直接使用以下 Bash 命令。

```bash
for label in gcc-7.3.0 gcc-9.3.0; do
    docker run --rm -v "$PWD:/workspace" -w /workspace \
        "a2ui-qt-toolchain:$label" sh /workspace/tools/container-build.sh "$label" || break
done
```

构建和 CTest 均成功后再启动。只改文档无需重建。更新程序、CMake 或界面资源后重新执行受控构建与预检。非标准构建目录可通过 `--build-dir /完整路径/构建目录` 显式指定。

## 2. 配置 Provider（可选）

```bash
scripts/configure_demo_provider.sh
```

按提示输入 API Key。私有配置自动复用，模型名默认 `deepseek-flash`。无需自然语言编排时可省略，本地组件与 DSL 操作仍可用。配置优先级和运行预算见[运行细节](ubuntu-runtime.md#provider-本地配置)。

## 3. 启动与退出

```bash
scripts/start_ubuntu_demo.sh
```

保持启动终端打开。窗口左侧为编排输入、导入导出、恢复默认与诊断区，右侧显示动态工作区。关闭窗口或终端 `Ctrl+C` 退出，脚本只清理本轮启动的进程，保留配置、业务记录和运行缓存。以后已有当前构建及配置时，直接执行启动命令即可。

### 业务模块与布局预设

启动脚本支持 `A2UI_WIDGET_PROFILE`，默认 `default` 启用三个业务模块。其他可信 profile 可分别选择 `legacy`（原计算及本地工具组合）、`calculation`、`local_tools`、`monitoring` 或 `empty`。例如：

```bash
A2UI_WIDGET_PROFILE=monitoring scripts/start_ubuntu_demo.sh
```

启动为 Qt 和 Backend 提供同一 Catalog、Schema 和默认布局；配置不一致时停止启动。默认布局及其他可用[预设](../shared/layout-presets/)可通过组件市场或现有导入入口应用。

## 4. 工作台操作

| 组件 | 业务操作 |
|---|---|
| Calculator | 四则运算，有效结果提交本地后端 |
| CalculationHistory | 查询最近 50 条计算记录、备注修改、删除和刷新 |
| CalculationStats | 展示记录数和最新表达式/结果 |
| Clock | 运行中的本地时钟 |
| NotePad | 编辑并保留同一实例的临时草稿 |
| MonitoringPointList | 选择监测点，联动概览与趋势 |
| EnvironmentOverview | 展示温湿度、更新时间和待确认告警数量 |
| EnvironmentTrend | 查看选定点的温湿度趋势，切换指标 |
| AlarmList | 选择告警并查看确认状态 |
| AlarmDetail | 查看并确认当前告警 |

计算历史和统计独立读取后端的新记录，正常情况下最多约 4 秒更新。监测数据为进程内模拟，后台独立推进，组件共享约 2 秒的查询并保留最新有效版本。

### 组件市场与手动布局编辑

- 点击左侧“组件市场”展开组件库，可按名称、类型或用途搜索，并按业务模块筛选。每个组件显示用途和实例限制；点击“添加”即可加入当前布局，单实例组件已存在时按钮会禁用并提示先移除已有组件。
- 打开“布局编辑”后，市场条目出现“拖拽”入口，工作台内每个业务组件显示“拖动”和“移除”把手。将组件拖到目标组件边缘可按预览插入、排序或构造正交嵌套容器；拖到容器空白处可追加；拖动过程不修改当前页面，取消或松开到无效位置不提交。
- 组件市场同时列出计算、工具、监测、跨模块混合、兼容和空白预设。引用未启用组件的预设会显示缺少的组件并禁用应用；应用预设会替换当前布局，空白预设会移除现有业务组件。
- 手动编辑和点击添加都经过同一确定性编译与原子提交，不调用模型 Provider。模型编排请求执行期间手动编辑入口禁用；手动编辑成功后的当前 Surface 会成为下一次 AI 编排的 `currentSurface`。组件边缘拖拽缩放及手动属性编辑的当前边界见[技术架构](technical-architecture.md#组件市场与手动布局编辑)。

### 自然语言编排

输入需求并点击“开始编排”，等待期间按钮暂时禁用。成功后已校验界面更新。失败时展开诊断查看错误码和建议，最后有效页面仍可使用。

可以直接尝试以下自然语言示例。

```text
把计算器放左边，历史记录放右边，宽度约 2:1
统计和时钟做左侧栏，其余放右侧
排成上下两行，每行两个区域
再添加一个独立计算器
```

“给页面设置蓝色背景和自定义字体”“用 Grid 跨列”或“添加执行脚本的按钮”等超出当前能力边界，会收到拒绝或错误引导。位置不明确的布局请求可由模型合理安排。

### DSL 导入、导出和恢复

- 导入 ≤64 KiB 的 UTF-8 SurfaceSpec JSON，校验通过才应用。可尝试[合法 Fixture](../shared/fixtures/surface-spec/valid/)和[评测数据索引](evaluation-data/README.md)中的可导入文件。
- 导出当前已应用 SurfaceSpec，选择 `.json` 文件保存。导出记录布局结构，业务记录和瞬时编辑状态由组件独立维护。
- 恢复默认会重新应用当前 profile 的可信预设，SQLite 计算记录和 Provider 配置继续保留。

## 5. 常见故障

| 提示或现象 | 操作 |
|---|---|
| 未找到合格 ELF、构建过期 | 重新完成第一节的构建与预检。保留首次编译错误排查 |
| 缺少 DISPLAY | 在已登录的 Ubuntu 图形桌面启动，或正确配置图形转发 |
| 默认回环端口冲突 | `scripts/start_ubuntu_demo.sh --port 8010` |
| Provider 配置权限过宽 | `chmod 600 config/provider.local.env` |
| Catalog 与 Registry/后端不一致 | 确认 profile 和生成物一致后重启，重新执行 `scripts/generate_widget_assets.py --check` |
| Backend `/health` 未就绪 | 查看 `${XDG_STATE_HOME:-$HOME/.local/state}/a2ui-qt-demo/backend.log` |
| 自然语言失败，其他功能正常 | 查看诊断并检查 Provider 配置和网络，必要时重新执行配置脚本 |
| 中文字体缺失 | 安装图形系统可用的 Noto CJK 等字体后重启应用 |

Qt/ICU、Python 缓存、进程和其他诊断见[Ubuntu 运行细节](ubuntu-runtime.md)。
