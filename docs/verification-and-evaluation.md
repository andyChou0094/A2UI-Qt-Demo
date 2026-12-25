# 验证与评测报告

## 当前结论

2026-12-25 在当前工作区复核以下入口。Backend 使用预检生成的 Linux Python 环境，Qt 使用受控 GCC 7.3.0/9.3.0 构建，未调用真实 Provider。原始历史报告保持原样，复跑方法见[复现入口](#复现入口)。

| 验证对象 | 本次结果 | 能说明什么 |
|---|---|---|
| 共享资产与 OpenSpec | 默认生成物检查通过，19 项主规格通过严格校验 | 结构与生成物一致，业务差距仍需场景测试 |
| Backend | 单元 116/116，集成 59/59 | 当前接口、监测规则、收藏存储和编排取消清理测试通过 |
| Qt 5.12.8 | GCC 7.3.0、9.3.0 的 CTest 各 20/20 | 包含监测快照与联动、宿主把手、市场、布局文件、工作台客户端、收藏预览迟到响应、登录失败重试和编排终止测试。容器内 Python 测试覆盖受依赖限制，因此另跑了上面的 Backend 套件 |
| 监测与模块装配 | 独立编排语料 HTTP 与 Qt 9/9，组件模块测试通过，六种启动配置生成 22 组截图 | 覆盖四类告警、按点统计、选择和趋势联动、确认、重排与旧版本保护 |
| 个人工作台 | 注册、重启、非法快照、凭证失效、六工作台联合和个人收藏冒烟通过 | 两个会话恢复 5、1 条轮次，并发保存 8 条，过期上下文追加 0 条；删除源会话并重启后收藏仍可查询，应用不创建会话或追加历史，收藏阶段零编排调用 |
| 登录与编排控制 | 登录失败保留窗口并可重试；编排终止恢复控制台，服务端取消任务并释放容量 | 登录窗口不关闭且再次提交成功；容量为 1 的真实冒烟在终止慢请求后成功重试，后端在途编排归零 |
| 冻结语料离线复跑 | 受控响应 140/140，历史原始响应 138/140，历史故障 3/3 | 两条原有分类差异稳定复现；历史复现标志通过。受控响应对这两条的意图标签做了调整，不能作为新模型成绩 |

**使用证据时先看范围。** 当前实现见[开发状态](development-status.md)。下列各节保留有比较价值的历史结果，原始报告、脚本和输入见[评测数据索引](evaluation-data/README.md)。早期界面截图对应各自构建，当前操作以[启动指南](getting-started.md)为准。

<a id="监测增强工作台预览与个人收藏验收2026-12-25"></a>
## 监测增强、登录与编排控制、工作台预览与个人收藏验收（2026-12-25）

使用真实 Qt、回环 FastAPI、临时 SQLite 和受控 Provider 验证已归档的[环境监测增强与工作台体验优化](../openspec/changes/archive/2026-12-25-enhance-monitoring-and-workspace/proposal.md)。原始结果、后端日志和 100%/125%/150% 三档缩放截图见 [artifacts/enhance-monitoring-and-workspace](../artifacts/enhance-monitoring-and-workspace/)。

- **模拟与告警规则**。[监测单元测试](../backend/tests/unit/test_monitoring.py)覆盖固定种子与受控时钟、连续波动、四类阈值边界、持续超限、恢复后重触发和 50 条历史满载淘汰；[集成测试](../backend/tests/integration/test_widget_profiles.py)核对阈值、触发依据、恢复时间和幂等确认。
- **共享状态与五类组件**。[Qt 监测测试](../tests/frontend/test_widget_modules.cpp)覆盖非法与缺字段快照、乱序响应、服务重启、确认失败保留最后有效状态、跨点定位、按点计数、范围与待确认筛选、列表阅读位置、单/多趋势、缺少选择器、单独详情和确认中改选重试。
- **宿主与只读预览**。[宿主测试](../tests/frontend/test_host_shell.cpp)核对浅色把手的图标、键盘焦点、标题留位和退出编辑；工作台冒烟在 900×700 窗口下检查标题与关闭入口不重叠、来源名称省略与全文提示、只读卡片图标/中文名称/同类序号/完整 ID 提示，以及主舞台与预览独立滚动。
- **个人收藏**。[仓库测试](../backend/tests/unit/test_workspace_repository.py)和 [API 测试](../backend/tests/integration/test_workspace_api.py)覆盖旧库升级、双账号同名隔离、非法快照、写入失败和重启；[工作台冒烟](../scripts/run_workspace_session_smoke.py)验证访客入口隐藏、命名与默认命名、删除确认、失效收藏保护、删除源会话后复用、无活动会话应用和“来源：收藏”。收藏预览的迟到响应用 `frontend_workspace_preview` 单独验证。冒烟结束时账号保留 4 条收藏，源会话已删除；收藏阶段后端记录中编排请求为 0。
- **登录反馈与编排终止**。[工作台测试](../tests/frontend/test_workspace_window.cpp)的 `loginFailureStaysInDialog` 验证未知账号、错误密码、空输入、等待中取消和成功重试，登录窗口保持打开并在窗口内显示统一提示；真实冒烟场景 `loginDialogFailure` 生成失败截图后完成登录。[客户端测试](../tests/frontend/test_composition_client.cpp)和[宿主测试](../tests/frontend/test_host_shell.cpp)验证终止后恢复控制台、忽略迟到候选和取消后重试；[并发测试](../backend/tests/integration/test_composition_concurrency.py)验证显式取消与断连取消均会清理 Provider 任务并释放容量。工作台冒烟在容量为 1 的后端上终止慢请求后成功重试，截图见 [composition-running.png](../artifacts/enhance-monitoring-and-workspace/scale-1.00/composition-running.png)、[composition-cancelled.png](../artifacts/enhance-monitoring-and-workspace/scale-1.00/composition-cancelled.png) 和 [login-failure.png](../artifacts/enhance-monitoring-and-workspace/scale-1.00/login-failure.png)。
- **联合回归**。Backend 单元 116/116、集成 59/59；双 GCC 的 CTest 各 20/20；六种启动配置 22 个截图场景通过；监测独立语料 9/9；离线受控语料 140/140，历史原始响应 138/140（差异仍是 PIC-057、PIC-080），历史故障回归通过。

**已知限制**。监测数据和告警历史只在进程内保留，阈值固定；没有阈值配置、告警等级、通知推送或真实设备接入。收藏只关联账号，不共享、无标签和版本管理；收藏与预览只保存和呈现布局结构，不包含计算记录、监测数据或笔记草稿。登录失败提示保持统一，不区分账号是否存在。编排终止会取消本地任务与 Provider 调用，但已发出的远端推理不保证停止。恢复默认仍走可信资源本地校验，未像导入一样请求 `/surface/import`。


## 组件模块化离线验收（2026-12-22）

[模块化验收](evaluation-data/widget-integration/)将旧五组件的编排语料与新增监测语料分开测试，保留了直接工厂和遗留 Adapter 两种接入方法。检查记录示例没有进入默认 Catalog，仍能在隔离环境中完成创建、重排、草稿保留、非法多实例拒绝和销毁。具体缺陷及对应测试见[组件审查](widget-integration-review.md)。

监测语料验证类型可用性、实例限制和业务 Action 拒绝。告警业务需要另测采样序列、快照和确认。编排成功不能证明各监测视图的统计范围一致。

## 组件市场与手动编辑离线验收（2026-12-22）

2026-12-23 [归档前复验](../artifacts/component-market/archive-recheck-20261223/)覆盖六种启动配置共 22 个场景，市场与编辑各 6 个截图场景。Qt 测试和[跨语言样本](../shared/fixtures/layout-plan/from-surface/)覆盖点击添加、拖放落点、排序、嵌套、移除、无效操作和编辑后 AI 使用最新布局。测试核对了实例复用与失败保护，当时没有另做桌面真鼠标全流程验收。

## 用户认证、会话管理及持久化验收（2026-12-23）

使用真实 Qt、回环 FastAPI、临时 SQLite 和受控 Provider。[双账号联合记录](../artifacts/user-session-persistence/joint/result.json)与[注册复验](../artifacts/user-session-persistence/registration/result.json)分别覆盖以下问题。

- **会话归属**。首次有效输入或显式保存才创建会话。预览其他会话不会改变活动会话和笔记实例。继续另一会话时重新建立业务实例。
- **保存与恢复**。模拟创建、追加响应丢失，重试没有产生重复记录。非法快照无法覆盖工作台。凭证在慢编排期间失效后没有误写轮次。
- **并发与业务操作**。六个工作台两轮请求中，8 次成功应用并保存，4 次过载拒绝。收尾在途编排归零。独立 HTTP 负载的结果见[容量摘要](../artifacts/user-session-persistence/capacity-summary.txt)。

会话变更于 2026-12-25 归档。复查新版界面时应重新生成[访客、历史预览与登录截图](ubuntu-runtime.md#界面与会话冒烟)，避免用早期深色侧栏截图验收浅色主题。

## 异步编排与并发模拟验收（2026-12-23）

[同步与异步对照](evaluation-data/composition-concurrency/README.md)采用同一台 4 CPU 主机、单进程 Uvicorn、本地模拟 Provider 和三轮固定负载。S0 是同步基线，A1 用较大连接池观察异步等待收益，A0 同时启用四路准入和四路连接池。

| 三轮对照 | S0 同步 | A1 异步 | A0 有限准入 |
|---|---:|---:|---:|
| 231 条固定请求中接纳 / 过载 | 231 / 0 | 231 / 0 | 87 / 144 |
| 每批结束后恢复成功 | 27/27 | 27/27 | 27/27 |
| 四路慢请求期间业务 p95 | 18.7 ms | 9.5 ms | 6.5 ms |
| 48 路突发时线程峰值 | 41 | 3 | 3 |
| 48 路突发三轮累计接纳 | 144 | 144 | 12 |

A0 的过载请求全部返回 HTTP 429，未调用模型或编译器。初次 A1 突发吞吐受到模拟器监听队列影响。将 backlog 从 5 提到 128 后，同等接纳量下 S0 和 A1 的吞吐分别为 24.52 和 32.30 次/秒。比较并发方案需同时控制模拟器、接纳数与负载类型。

### 综合收益、当前瓶颈与容量建议

[真实多工作台实验](evaluation-data/composition-concurrency/real-live-20261223/README.md)从冻结语料抽取 40 条请求，采用五组件 legacy 配置。32 次实际模型调用中，22 个允许结果均渲染成功，10 个拒绝正确，固定判分通过 29/32。另 8 条因过载没有调用模型。40 条均通过工作台状态保护检查。

[本地模拟阶梯](evaluation-data/composition-concurrency/capacity-sweep-20261223/README.md)覆盖 8、16、32、64 路，2160/2160 HTTP 终态和 240/240 Qt 终态符合预期。终态包括预期拒绝与故障，不能换算为成功渲染数或真实模型并发能力。

#### 当前性能瓶颈

| 现象 | 观察 | 开发判断 |
|---|---|---|
| 真实模型等待 | Provider p95 为 26.075 秒，Qt 端到端 p95 为 26.110 秒，Renderer p95 为 7 毫秒 | 首先拆分网络和模型耗时，不能单凭两次运行把长尾归因于异步改造 |
| 64 个工作台轮询 | 含计算历史和统计时 Backend 线程峰值为 41，仅保留计算器时为 2 | 业务轮询带来额外压力。界面组件数也变了，端到端差值无法全部归因于后端 |

本地默认保留四路即时准入。提高容量前，应固定语料与到达率，测量持续负载下的接纳率、业务延迟、超时和资源回收，再结合供应商额度判断。短批次模拟尚不能给出生产容量承诺。

## 真实 Provider 与 Qt 联合评测

### 语料和判定依据

[冻结语料 v1](../shared/evaluation/provider-intent-coverage-v1.json)使用历史五组件范围。固定判分规则（oracle）对明确布局检查组件、数量、相对关系、稳定身份、实际提交和意图类别。模糊布局允许受控近似或安全备用。拒绝类要求错误码正确、无布局且不进入后续解析、编译和渲染。

### Provider 输出可靠性真实复验

2026-12-21 的[串行复验](provider-output-reliability-real-results.json)共 140 次请求，运行标识为 `intent-reliability-20261220T232603Z`。报告记录的请求与响应模型名为 `deepseek-flash`，没有精确模型版本信息。

| 类别 | 固定判分通过 | 解释 |
|---|---:|---|
| 明确布局 | 58/60 | 逐例复核两条差异后，60 条均满足实际业务增删或位置要求 |
| 模糊布局 | 25/25 | 原计划均可渲染 |
| 能力越界、未知组件、非编排 | 25/25、15/15、15/15 | 共 55 条正确拒绝，下游零调用 |
| 合计 | 138/140 | 85 个允许结果均由原模型计划生成并实际渲染 |

### 对照首轮与已修复问题

<a id="eval-04统一模型输出字段和布局属性错误"></a>

[首轮](provider-intent-coverage-v1-real-results.json)和复验均为 138/140，但原计划合法数由 82/85 提升到 85/85。首轮 PIC-028 将容器误作业务叶，PIC-038 混写决策和类别，PIC-123 用像素值代替间距枚举并回退到空布局。复验时三条均返回合规计划。离线故障注入另验证了空业务布局跳过备用的行为。

### 当前待评审的分类边界

PIC-057 要求新增独立时钟，PIC-080 要求新增笔记并保留旧笔记。两条均实现增量目标，但未指定位置，模型标为 `ambiguous_layout`，冻结标注为 `layout`。因此历史原始报告保留 `enablementGatePassed=false` 和原评分。[归档决定](../openspec/changes/archive/2026-12-21-improve-provider-output-reliability/tasks.md)接受这两条业务结果。未来若调整分类，应按[新版本评审](evolution-and-scaling-plan.md#三意图与布局语义的评测闭环)另行记录。

## 重要历史证据

早期[七场景报告](llm-acceptance-results.json)保留布局和稳定身份验证。[50 样本基线](provider-baseline-results.json)中的 PB-048 对样式请求返回合法但等价的布局，说明结构合法不等于满足意图。PB-008 是传输失败，PB-049 曾耗时 68.483 秒。这些案例用于故障回归，不能把 40 份合法布局解释为业务通过率。

## 复现入口

先按照[启动指南](getting-started.md)准备受控构建，并在同一 Bash 终端按[复用预检环境](ubuntu-runtime.md#复用预检环境)设置 `workspace_python`。以下命令均在仓库根目录执行，不需要模型密钥。

### 按改动选择测试

| 改动 | 优先验证 |
|---|---|
| 监测规则与数据 | 单元目录的 `test_widget_assets.py`、集成目录的 `test_widget_profiles.py`，再运行 Qt 的 `frontend_widget_modules` |
| 布局编辑和预览 | `frontend_layout_plan_builder`、`frontend_component_market`、`frontend_host_shell`、`frontend_workspace_preview`，补做[界面冒烟](ubuntu-runtime.md#界面与会话冒烟) |
| 登录与编排终止 | `frontend_workspace_login`、`frontend_composition_client`、`frontend_host_shell`、[并发测试](../backend/tests/integration/test_composition_concurrency.py)和[工作台冒烟](ubuntu-runtime.md#界面与会话冒烟) |
| 账号、会话和收藏 | `test_workspace_repository.py`、`test_workspace_api.py`、`frontend_workspace_client`、`frontend_workspace_login` 和[工作台冒烟](ubuntu-runtime.md#界面与会话冒烟)。冒烟覆盖登录失败重试、收藏创建、隔离、应用、删除、源会话删除后复用和失效快照 |
| 编译器或协议 | 双端校验、共享样本、编排重放和双 GCC 回归。改变组件定义后还应检查生成物 |

### Backend 与规格

```bash
"$workspace_python" -m unittest discover -s backend/tests/unit
"$workspace_python" -m unittest discover -s backend/tests/integration
"$workspace_python" scripts/generate_widget_assets.py --check
"$workspace_python" scripts/check_source_policy.py
openspec validate --all --strict
```

只运行某个测试文件时，在对应的 `discover` 命令后追加 `-p test_widget_assets.py` 等文件名。

### 使用已有构建重跑 Qt 测试

以下命令使用只读仓库挂载，测试日志写入容器临时目录。定向测试可在 `ctest` 命令后追加 `-R frontend_widget_modules`。

```bash
for label in gcc-7.3.0 gcc-9.3.0; do
    docker run --rm -v "$PWD:/workspace:ro" \
        --tmpfs "/workspace/build-$label/Testing" \
        -w "/workspace/build-$label" "a2ui-qt-toolchain:$label" \
        ctest --output-on-failure || break
done
```

### 离线 HTTP 与 Qt 重放

先转发输入、输出及配置变量。监测语料依赖 `A2UI_REPLAY_PROFILE`，缺少它会用错组件集合。报告写入新的临时目录。

```bash
out="$(mktemp -d)"
qt_replay_command="docker run --rm -v '$PWD:/workspace:ro' -v '$out:$out' \
  -e A2UI_REPLAY_INPUT -e A2UI_REPLAY_OUTPUT -e A2UI_REPLAY_PROFILE \
  a2ui-qt-toolchain:gcc-9.3.0 \
  /workspace/build-gcc-9.3.0/tests/a2ui_test_surface_batch_rendering replayHttpResults"
TMPDIR="$out" "$workspace_python" scripts/run_monitoring_composition.py \
  --qt-replay-command "$qt_replay_command" --output "$out/monitoring.json"
TMPDIR="$out" "$workspace_python" scripts/run_composition_regression.py --full-offline \
  --corpus shared/evaluation/provider-intent-coverage-v1.json \
  --qt-replay-command "$qt_replay_command" --output "$out/intent.json"
```

查看 `intent.json` 的 `offline.groups.all`、`historicalFullReplay.groups.all` 和 `historicalFaultRegression`。历史重现成功由 `historicalReproductionPassed` 标记。未请求真实模型时，不能用顶层真实验收标志评价离线测试。需要追溯具体样本时查[评测数据索引](evaluation-data/README.md)。
