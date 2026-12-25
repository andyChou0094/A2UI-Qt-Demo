# QWidget 业务模块接入指南

只改变既有组件的显示或业务联动时，先检查对应业务模块和 Service。需要增加可独立编排的业务类型时，再按本文登记元数据、工厂和测试。

## 1. 模块结构及依赖

| 入口 | 责任 |
|---|---|
| [main.cpp](../frontend/app/main.cpp) | 加载主题与有效 Catalog，创建 WorkspaceWindow |
| [WorkspaceWindow::replaceWorkspace](../frontend/app/WorkspaceWindow.cpp) | 按启用模块为每个工作台创建 Service、注册工厂、检查 Registry 与 Catalog 一致，再建立 HostShell |
| [应用构建目标](../frontend/app/CMakeLists.txt) | `a2ui_workspace_window` 链接三个 feature target。通用 Registry、编排与宿主目标不反向依赖具体业务组件 |
| [Demo 后端](../backend/demo_app.py) | 按启用模块挂载计算、监测 Router 和生命周期。个人工作台接口独立挂载。纯前端工具无需业务 Router |

## 2. 接入步骤

1. 定义模块及组件元数据，见 [模块目录](../shared/catalog/modules/)。声明稳定 `type`、`version`、中文 `displayName`、`module`、`description`、`multiple`、空的 `allowedDisplayFields` 和现有 `layoutHints`。
2. 实现 QWidget 及可信工厂，创建业务模块 CMake target 并在 `frontend/CMakeLists.txt` 引用。在 `a2ui_workspace_window` 链接该 target，并在 `replaceWorkspace` 中按模块名注册。必要时在 Backend 装配 Router 及生命周期。
3. 在 [可信 profile](../shared/catalog/profiles/) 中启用模块，选择包含已授权类型的默认预设。用[预检环境](ubuntu-runtime.md#复用预检环境)执行 `"$workspace_python" scripts/generate_widget_assets.py` 更新默认 Catalog、Schema 与预设生成物。其他 profile 使用 `--profile <name> --output <独立目录>`。执行 `--check` 验证默认产物。
4. 测试实际创建、禁用、实例限制、重排、暂存失败、移除和业务交互。Backend/Qt 共享有效 Catalog，启动阶段比较 Registry 类型、Catalog 摘要和启用模块。

已实现的监测模块涉及 `frontend/features/monitoring/`、`backend/business/monitoring/`、该模块的元数据、profile 和预设，以及两个应用装配入口与 CMake 链接项。通用 Renderer、LayoutPlan 和 SurfaceSpec 结构未为监测增加业务类型分支。

## 3. 存量 QWidget 改造及接入案例

### 3.1 先确定组件边界

对照原业务界面，找到一个能够独立完成明确任务的 QWidget，例如检查记录输入区、设备运行报表或告警详情。一个业务组件可以包含多层 Qt Layout、表格、子控件和自有状态。SurfaceSpec 中的业务叶代表这个完整容器，HostShell 只管理其外层位置与生命周期。

| 原实现特征 | 接入方式及改造 |
|---|---|
| 已经有 `QWidget(parent)`、内部布局和独立业务信号 | 直接注册。保留实现、`.ui` 文件、事件处理和业务方法 |
| 页面继承 `QMainWindow` 或使用独立操作区域 | 优先抽取其 centralWidget 相关内容为可嵌入 QWidget，由原窗口和工作台分别实例化 |
| 旧窗口可安全设为普通子 QWidget | 薄 Adapter 创建新的遗留控件实例，设置 parent 和 `Qt::Widget`，使用 Adapter 内部布局托管 |
| 依赖 `QDialog::exec()`、顶层窗口标志、固定屏幕坐标 | 将需要嵌入的内容提取为 QWidget。需要弹窗的业务操作仍由可信点击信号控制 |
| 使用全局单例绑定当前页面，或持有其他组件指针 | 将输入与编辑状态留在实例中，共享业务数据与选择移动至模块 Service/Context |
| 构造时提交数据库、启动外部任务或开启资源 | 将写入移到用户显式业务操作，读取以 QObject 生命周期管理，允许暂存创建失败后清理 |
| 假定尺寸固定或调用绝对坐标布局 | 使用 Qt Layout 和正确的 `sizeHint/minimumSizeHint/QSizePolicy`，重排时接受新的 parent 与实际分配尺寸 |

### 3.2 可直接嵌入的新组件

以一个检查记录输入区为例。现有业务代码已经是可嵌入 QWidget 时，注册入口创建独立实例。以下为简化示例，测试类型没有加入默认 Catalog。

```cpp
// inspection/InspectionInput.h
class InspectionInput : public QWidget {
public:
    explicit InspectionInput(QWidget *parent)
        : QWidget(parent)
    {
        auto *layout = new QVBoxLayout(this);
        editor_ = new QLineEdit(this);
        layout->addWidget(editor_);
    }

private:
    QLineEdit *editor_;
};

// inspection/InspectionRegistration.cpp
bool registerInspectionWidgets(a2ui::WidgetRegistry &registry, QString *error)
{
    return registry.registerFactory(QStringLiteral("InspectionInput"),
        [](QWidget *parent) {
            return new InspectionInput(parent);
        }, error);
}
```

对于已有 Service 的类，将工厂替换为 `[service](QWidget *parent) { return new InspectionInput(service, parent); }`。原组件中的按钮点击、信号、数据查询和局部编辑方式照常运行。每次调用独立创建对象，禁止返回已存在的 QWidget 或缓存单例。

### 3.3 无法直接嵌入的旧控件

下面展示已有 `LegacyInspectionPanel` 构造时没有 parent、通常作为独立窗口使用，但其内容能在普通子 QWidget 中安全工作的情况。

```cpp
registry.registerAdapterFactory(QStringLiteral("LegacyInspectionPanel"),
    [](QWidget *parent) {
        auto *adapter = new QWidget(parent);
        auto *layout = new QVBoxLayout(adapter);

        auto *legacy = new LegacyInspectionPanel();  // 新建遗留实例
        legacy->setParent(adapter, Qt::Widget);
        layout->addWidget(legacy);

        return adapter;
    }, &error);
```

如果遗留控件必须创建顶层 native window、经构造函数调用 `show()`、启动模态循环或要求全局单例，不能直接使用上述薄 Adapter，需要先改造其内容和资源生命周期。Adapter 不接管已有活跃窗口，不读取或重建遗留控件内部树。

Registry 执行工厂前核对 GUI 线程，要求新建、非顶层、指定 parent 所有权的 QWidget，拒绝借用既有对象及重复类型。组件需支持 reparent 和安全销毁。组件若意外自行销毁，Renderer 的受保护指针避免下一次重排访问悬空对象，并可重新创建该类型。接入时仍应取消遗留窗体的关闭自删行为。组件允许自定义内部主题与尺寸，涉及复杂 native 控件时要继续执行实际业务认证。

### 3.4 从业务组件到协议能力

在模块文件 `shared/catalog/modules/inspection_example.json` 增加组件元数据。测试用完整样本见 [inspection_example.json](../shared/fixtures/widget-integration/inspection_example.json)。

```json
{
  "type": "InspectionInput",
  "version": "1.0",
  "displayName": "检查记录输入",
  "module": "inspection_example",
  "description": "编辑本地检查说明。",
  "multiple": true,
  "allowedDisplayFields": [],
  "layoutHints": {"roles": ["input"], "preferredAxis": "either"}
}
```

如果实际部署该模块，新增 `frontend/features/inspection_example/CMakeLists.txt`，声明静态 `a2ui_feature_inspection_example`，链接 Qt 与 Registry。在 `frontend/CMakeLists.txt` 增加子目录，并在 `frontend/app/CMakeLists.txt` 将其链接到 `a2ui_workspace_window`。在工作台创建时调用它的注册函数。需要 Backend 的组件增加业务 Router 和生命周期，在 `backend/demo_app.py` 的模块装配表登记。最后在可信 profile 启用模块，执行生成命令，提供相应可选预设。无需在 Compiler 或 Qt Renderer 增加检查记录相关逻辑。

用户或模型通过 LayoutPlan 引用类型，Compiler 分配最终 ID。下例展示编译后的 SurfaceSpec。

```json
{
  "version": "0.1",
  "surfaceId": "main",
  "root": "root",
  "nodes": [
    {"id": "root", "type": "Row", "children": ["inspection-input-1", "inspection-panel-1"]},
    {"id": "inspection-input-1", "type": "InspectionInput"},
    {"id": "inspection-panel-1", "type": "LegacyInspectionPanel"}
  ]
}
```

重排时复用相同 `id/type` 键对应的两个实际 QWidget，已经输入的说明会随实例保留。用户删除组件时，组件及其子控件销毁。单实例组件重复出现则整份目标被拒绝。业务方法、API URL、通用事件及 Qt 信号都保留在可信代码。

### 3.5 独立接入认证

项目提供测试专用的检查记录元数据和两个组件，一种直接工厂，一种遗留 Adapter。Backend 测试把该模块装入隔离的元数据目录，生成有效 Catalog 并验证新类型、长类型 ID、实例限制和确定性编译。Qt 测试直接加载示例元数据对应的临时 Catalog，注册全新工厂，实际创建、重排、保留草稿、拒绝非法多实例并销毁。默认 Catalog 无需加入此示例。命令中的 `workspace_python` 见[复用预检环境](ubuntu-runtime.md#复用预检环境)。

```bash
"$workspace_python" -m unittest discover -s backend/tests/unit -p test_widget_assets.py

docker run --rm -e QT_QPA_PLATFORM=offscreen -v "$PWD:/workspace:ro" \
  a2ui-qt-toolchain:gcc-9.3.0 /workspace/build-gcc-9.3.0/tests/a2ui_test_widget_modules \
  independentNewTypeAndLegacyAdapterRequireOnlyMetadataAndFactories
```

实际代码见 [Qt 接入测试](../tests/frontend/test_widget_modules.cpp) 和 [Backend 扩展测试](../backend/tests/unit/test_widget_assets.py)。该示例证明新增组件类型不要求修改通用布局协议和核心算法。真实设备、线程、服务和 native 控件的兼容仍以实际接入认证为准。

## 4. 业务状态与异步请求

- **实例状态**。计算输入、笔记和趋势指标跟随 QWidget。重排同一工作台中的相同 ID 和类型时保留，移除实例后不能依靠快照恢复。
- **模块共享状态**。同一工作台需要共享选择、查询或写入结果时，向工厂注入该工作台的 Service。用业务 ID 和请求 ID 识别回包，避免直接访问另一张卡片。参见[现有业务数据归属](technical-architecture.md#业务组件与数据归属)。
- **生命周期**。以消费组件作为 QObject 连接上下文，释放最后一个消费者时停止无用轮询。暂存失败、切换会话和退出时都要释放消费者。构造函数不得自动提交业务写入。
- **预览**。历史预览只注册只读卡片，不能因查看旧布局启动计时、轮询或业务写入。验证“继续会话”时另检查新实例没有继承旧工作台的局部状态。

### 4.1 异步编排的协议衔接

业务读写无需经过模型。布局请求等待期间组件仍应可操作，业务结果不能直接覆盖宿主的有效 Surface。异步布局回包通过请求身份和基准版本检查后，在 GUI 线程统一提交。参见[工作台提交与文档](technical-architecture.md#工作台提交与文档)。

## 5. 接入认证矩阵

| 场景 | 验证要点 | 验收入口 |
|---|---|---|
| 直接工厂 / Adapter | parent、非顶层、尺寸、reparent、销毁 | `frontend_widget_registry` |
| 有效 Catalog 与 Registry | 类型集合、缺项、重复、单实例、禁用 | `frontend_widget_modules`、`test_widget_assets.py` |
| 布局重排 / 暂存失败 | 同 ID 对象复用、旧布局及局部状态保护 | `frontend_surface_renderer`、`frontend_reconciliation_state` |
| 独立计算组件 / 并发持久化 | 本地结果、请求归属、备注和删除、轮询 | `frontend_demo_widgets`、`frontend_calculation_service` |
| 监测组件 | 选择联动、趋势、确认、旧快照、停止轮询 | `frontend_widget_modules`、`test_widget_profiles.py` |
| 统一布局提交 | 版本、过期请求、失败、预设 | `frontend_widget_modules`、`frontend_host_shell` |
| 工作台切换与预览 | 独立实例、迟到响应隔离、预览无业务副作用 | `frontend_workspace_client`、[会话联合测试](ubuntu-runtime.md#界面与会话冒烟) |
| 配置与渲染 | 零模块、单模块、混合、缩放与可达性 | `scripts/run_widget_profile_smoke.py` |

当前认证范围为这十类 Demo 组件和受控 Qt 5.12.8/C++14。真实遗留业务组件的 ABI、native 子窗口、尺寸策略、生产权限及异步调用需要按实际接入对象复核。
