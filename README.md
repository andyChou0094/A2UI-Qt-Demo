# A2UI Qt 受控组件编排 Demo

这个 Demo 让用户用自然语言或拖拽重新组合现有 C++ QWidget。例如把计算器和计算历史从上下排列改为左右排列，计算器仍保留已输入的数字，历史记录继续从后端读取。

开发者决定哪些组件可以使用。模型只提出布局计划，后端将计划编译成完整布局，Qt 校验后才替换页面。模型不能执行脚本、调用业务接口或指定样式。

## 快速体验

在 Ubuntu 图形终端进入仓库根目录。已有受控构建时运行以下命令。首次构建或预检失败请先看[启动指南](docs/getting-started.md)。

```bash
scripts/start_ubuntu_demo.sh --preflight-only
scripts/start_ubuntu_demo.sh
```

无需账号或模型密钥即可试用。先在“本地笔记”输入文字，再开启“布局编辑”，用“拖动”把手移动笔记，检查文字是否保留。打开“组件市场”可切换预设。切换预设可能移除当前组件，请先复制需要保留的草稿。

需要自然语言编排时，退出程序，运行 `scripts/configure_demo_provider.sh` 后重新启动。可尝试“保留现有组件，把计算器放在计算历史左边”；等待期间可以点击“终止编排”停止等待。

## 当前能做什么

| 目标 | 可用功能 |
|---|---|
| 组织工作台 | 浏览、搜索和添加组件，拖动、嵌套、移除，导入导出布局或恢复默认。布局支持 Row/Column 和相对权重 |
| 使用业务组件 | 计算与记录管理、本地时钟与临时笔记、三处模拟温湿度、按点统计与选择联动、四类阈值告警及确认。三个模块共十类组件，可按部署配置启用 |
| 继续上次工作 | 注册或登录后，AI 布局实际应用成功时自动保存轮次。手动调整后点击“保存布局”。可继续旧会话，也可在右侧预览并应用历史布局或个人收藏 |
| 控制操作 | 登录失败保留登录窗口并在窗口内提示原因；AI 编排等待期间可终止当前请求并恢复控制台 |

**保存布局只记录布局结构。** 计算记录单独持久化，笔记草稿不会随会话恢复。历史会话与个人收藏共用右侧只读预览，应用后仍需按工作会话规则保存。监测规则、组件联动与收藏行为见[开发状态](docs/development-status.md)及[变更归档](openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/proposal.md)。

## 开发者阅读路径

1. 从[开发状态](docs/development-status.md)查目标功能、主规格、实现入口及已知差距。首次接手开发可直接看[下一步工作清单](docs/next-development-tasks.md)。
2. 从[技术架构](docs/technical-architecture.md)了解布局提交、组件复用和数据归属。接入存量 QWidget 时参考[组件接入指南](docs/widget-integration-guide.md)。
3. 按[验证与评测报告](docs/verification-and-evaluation.md#复现入口)选择测试。历史结果和适用范围见[评测数据索引](docs/evaluation-data/README.md)。

## 文档地图

| 主题 | 入口 |
|---|---|
| 运行与排查 | [启动与操作](docs/getting-started.md) · [配置、数据与进程](docs/ubuntu-runtime.md) · [工具链矩阵](docs/toolchain-matrix.md) |
| 行为约定 | [OpenSpec 主规格](openspec/specs/) · [变更归档](openspec/changes/archive/) |
| 设计依据 | [架构决策](docs/adr/) · [布局模型比较](docs/research/generative-ui-layout-comparison.md) · [早期调研经验](A2UI调研.md) |
| 复盘与演示 | [组件接入审查](docs/widget-integration-review.md) · [历史路线回顾](docs/change-implementation-roadmap.md) · [演示与答辩](docs/interview-defense-guide.md) · [待评估方向](docs/evolution-and-scaling-plan.md) |
