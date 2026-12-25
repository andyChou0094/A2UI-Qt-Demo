# 早期 A2UI 与 Qt 接入调研摘记

早期调研讨论了如何让模型重组已有 Qt 界面。项目最终采用 C++ QWidget、受控布局计划和原生渲染器。早期的 PySide6 原型、工具调用示例和 A2UI 消息草案仅用于选型。当前可执行步骤见[启动指南](docs/getting-started.md)，实际协议见[技术架构](docs/technical-architecture.md)。

## 对接入最有用的三个判断

1. **先找业务边界**。一张可独立完成任务的面板通常比一个按钮更适合注册。面板内部继续处理输入、信号槽、错误反馈和服务调用。详见[完整组件决策](docs/adr/0001-agent-composes-only-registered-components.md)。
2. **区分声明与构造**。Catalog 告诉模型有哪些类型可用，Qt Registry 维护实际工厂。仅增加类型描述无法创建控件。顶层旧窗口要先评估能否提取内容区或使用薄 Adapter。
3. **验证身份与生命周期**。两张笔记卡片类型相同，内容却属于不同对象。重排时必须明确引用哪个实例，同时处理 QObject 父子关系、移除、焦点和失败回退。详见[稳定身份决策](docs/adr/0002-surface-compiler-owns-stable-identity.md)。

## 隔离故障的顺序

先用[固定布局](shared/fixtures/surface-spec/valid/)验证注册和渲染。再用市场添加、手动重排验证编译和对象复用。最后接入自然语言，检查意图分类、计划和最终布局。前两步无需模型密钥，有助于把控件接入问题与模型输出问题分开。

外部方案及调研时的资料见[布局模型比较](docs/research/generative-ui-layout-comparison.md)。需要查阅原始选型讨论时，可在仓库根目录运行 `git show 1587bcc:A2UI调研.md`。
