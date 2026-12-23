# QWidget 业务模块接入指南

更新日期：2026-12-22

## 1. 模块结构及依赖

Qt 业务模块放在 `frontend/features/<module>/`，各自提供静态 CMake target、QWidget 源码、Service 及注册入口。纯前端工具无需 Backend 模块；需要服务的模块在 `backend/business/<module>/` 提供 Router、业务模型、资源及生命周期。应用装配分别集中在 `frontend/app/main.cpp` 与 `backend/demo_app.py`。

`a2ui_component_registry` 提供工厂注册和 Catalog 读取；`a2ui_composition` 与 `a2ui_app_shell` 仅链接通用库及 Qt。业务模块依赖 Registry，最终应用显式链接三个 feature target。Backend Agent 只依赖共享 Catalog 和编排合同。计算业务的原路径、SQLite 记录及 CRUD 保持兼容。

## 2. 接入步骤

1. 定义模块及组件元数据，见 [模块目录](../shared/catalog/modules/)。声明稳定 `type`、`version`、中文 `displayName`、`module`、`description`、`multiple`、空的 `allowedDisplayFields` 和现有 `layoutHints`。
2. 实现 QWidget 及可信工厂，创建业务模块 CMake target 并在 `frontend/CMakeLists.txt` 引用。应用入口显式链接该 target，并在模块启用时调用注册函数。必要时在 Backend 装配 Router 及生命周期。
3. 在 [可信 profile](../shared/catalog/profiles/) 中启用模块，选择包含已授权类型的默认预设。用 `python3 scripts/generate_widget_assets.py` 更新默认 Catalog、Schema 与预设生成物；其他 profile 使用 `--profile <name> --output <独立目录>`。执行 `--check` 验证默认产物。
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
| 依赖 `QDialog::exec()`、顶层窗口标志、固定屏幕坐标 | 将需要嵌入的内容提取为 QWidget；需要弹窗的业务操作仍由可信点击信号控制 |
| 使用全局单例绑定当前页面，或持有其他组件指针 | 将输入与编辑状态留在实例中，共享业务数据与选择移动至模块 Service/Context |
| 构造时提交数据库、启动外部任务或开启资源 | 将写入移到用户显式业务操作，读取以 QObject 生命周期管理，允许暂存创建失败后清理 |
| 假定尺寸固定或调用绝对坐标布局 | 使用 Qt Layout 和正确的 `sizeHint/minimumSizeHint/QSizePolicy`，重排时接受新的 parent 与实际分配尺寸 |

### 3.2 可直接嵌入的新组件

以一个检查记录输入区为例。现有业务代码已经是可嵌入 QWidget 时，注册入口只需创建一个新实例并注入可信 Service。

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

Registry 执行工厂前核对 GUI 线程，要求新建、非顶层、指定 parent 所有权的 QWidget，拒绝借用既有对象及重复类型。组件需支持 reparent 和安全销毁。组件若意外自行销毁，Renderer 的受保护指针避免下一次重排访问悬空对象，并可重新创建该类型；接入时仍应取消遗留窗体的关闭自删行为。组件允许自定义内部主题与尺寸，涉及复杂 native 控件时要继续执行实际业务认证。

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

如果实际部署该模块，新增 `frontend/features/inspection_example/CMakeLists.txt`，声明静态 `a2ui_feature_inspection_example`，链接 Qt 与 Registry。在 `frontend/CMakeLists.txt` 增加子目录，并在 `frontend/app/CMakeLists.txt` 链接应用；Qt 主入口的模块装配表增加同名注册函数。需要 Backend 的组件增加业务 Router 和生命周期，在 `backend/demo_app.py` 的模块装配表登记。最后在可信 profile 启用模块，执行生成命令，提供相应可选预设。无需在 Compiler 或 Qt Renderer 增加检查记录相关逻辑。

用户或模型通过 LayoutPlan 引用类型，Compiler 分配最终 ID；对应 SurfaceSpec 例如：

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

重排时复用相同 `id/type` 键对应的两个实际 QWidget，已经输入的说明会随实例保留。用户删除组件时，组件及其子控件销毁；单实例组件重复出现则整份目标被拒绝。业务方法、API URL、通用事件及 Qt 信号都保留在可信代码。

### 3.5 独立接入认证

项目提供测试专用的检查记录元数据和两个组件，一种直接工厂，一种遗留 Adapter。Backend 测试把该模块装入隔离的元数据目录，生成有效 Catalog 并验证新类型、长类型 ID、实例限制和确定性编译；Qt 测试直接加载示例元数据对应的临时 Catalog，注册全新工厂，实际创建、重排、保留草稿、拒绝非法多实例并销毁。生产 Catalog 无需加入此示例。

```bash
python3 -m unittest discover -s backend/tests/unit -p test_widget_assets.py

docker run --rm -e QT_QPA_PLATFORM=offscreen -v "$PWD:/workspace"   a2ui-qt-toolchain:gcc-9.3.0   /workspace/build-gcc-9.3.0/tests/a2ui_test_widget_modules   independentNewTypeAndLegacyAdapterRequireOnlyMetadataAndFactories
```

实际代码见 [Qt 接入测试](../tests/frontend/test_widget_modules.cpp) 和 [Backend 扩展测试](../backend/tests/unit/test_widget_assets.py)。该示例证明新增组件类型不要求修改通用布局协议和核心算法；真实设备、线程、服务和 native 控件的兼容仍以实际接入认证为准。

## 4. 业务状态与异步请求

- 组件局部状态由该 QWidget 实例拥有，计算输入、笔记、趋势指标等在相同 ID 和类型重排时保留。
- 计算模块通过共享 `CalculationService` 发起固定 API 调用，Calculator 写入状态按请求 ID 更新。History 写入完成按请求 ID 与记录 ID 归属，同一业务记录不并发提交冲突写操作；列表按稳定记录 ID 保留草稿与选择，记录不可用时禁用保存和删除。相同 URL 的在途读取由共享 Service 合并。
- 监测模块通过 `MonitoringContext` 保存点和告警选择，`MonitoringService` 维护有效快照、单在途查询和告警确认。监测消费者销毁后停止无用轮询；确认成功后的旧快照不能覆盖新 revision；监测进程重启通过 `instanceId` 识别新数据源，确认请求携带来源实例标识，防止对重新使用的告警 ID 误操作。
- QObject 信号连接以组件为上下文。模块 Service 的生命周期覆盖其所有工作台组件；应用关闭时先销毁工作台，再释放模块 Service。Backend 使用模块生命周期逆序关闭模拟任务及 SQLite Repository。
- 业务写入只响应可信组件里的显式操作。编排合同继续限制布局与组件增删，业务 Action、API 参数、信号槽和任意代码保持受控关闭。

### 4.1 后续异步编排的协议衔接

**目前** `/compose` 为 FastAPI 同步端点，由线程池执行单次 LLM 阻塞调用；Qt 通过网络异步等待完整 Surface。业务组件的定时读取与自身 Service 独立于编排。市场点击添加与手动编辑通过 `SurfaceCompileClient` 进入确定性编译链路，预设经文档校验。WorkspaceController 为每次布局请求保存 `Request{identity, revision}`，其中 identity 为本地请求身份，revision 为发起时的有效布局版本。收到候选后仅在身份仍有效且 revision 未变化时进入同一个原子提交入口。

后续引入原生异步编排任务时，应把任务身份、会话身份、基准版本、任务状态、取消/超时和请求结果放在任务 API 的传输与控制上下文。服务端任务使用发起时的 Catalog、Policy、当前 Surface 快照编译候选；客户端根据任务身份关联本地 Request，交给同一 WorkspaceController。后台任务成功只说明候选已生成，工作台成功仍以 Renderer 实际提交为准。

```text
现有同步 /compose  ─┐
                    ├─ 候选 Surface + 请求身份/基准版本
后续异步任务结果   ─┘             ↓
                       WorkspaceController.submit
                                  ↓
                          Validator → Renderer
```

LayoutPlan/SurfaceSpec 仍只承载声明式布局，没有业务任务状态或执行代码。后续独立 Change 需要设计任务传输、资源隔离和取消语义，复用上述候选提交机制；当前不增加任务 API，也不调整原模型调用方式。详见[下一步工作清单](next-development-tasks.md)。

## 5. 接入认证矩阵

| 场景 | 验证要点 | 验收入口 |
|---|---|---|
| 直接工厂 / Adapter | parent、非顶层、尺寸、reparent、销毁 | `frontend_widget_registry` |
| 有效 Catalog 与 Registry | 类型集合、缺项、重复、单实例、禁用 | `frontend_widget_modules`、`test_widget_assets.py` |
| 布局重排 / 暂存失败 | 同 ID 对象复用、旧布局及局部状态保护 | `frontend_surface_renderer`、`frontend_reconciliation_state` |
| 独立计算组件 / 并发持久化 | 本地结果、请求归属、备注和删除、轮询 | `frontend_demo_widgets`、`frontend_calculation_service` |
| 监测组件 | 选择联动、趋势、确认、旧快照、停止轮询 | `frontend_widget_modules`、`test_widget_profiles.py` |
| 统一布局提交 | 版本、过期请求、失败、预设 | `frontend_widget_modules`、`frontend_host_shell` |
| 配置与渲染 | 零模块、单模块、混合、缩放与可达性 | `scripts/run_widget_profile_smoke.py` |

当前认证范围为这十类 Demo 组件和受控 Qt 5.12.8/C++14。真实遗留业务组件的 ABI、native 子窗口、尺寸策略、生产权限及异步调用需要按实际接入对象复核。
