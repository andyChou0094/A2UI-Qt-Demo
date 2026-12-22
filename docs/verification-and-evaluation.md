# 验证与评测报告

更新日期：2026-12-22（Asia/Shanghai）

## 当前结论

项目验证存量 Qt 组件在自然语言驱动下的受控编排能力。当前方案由单次模型生成、能力门控、确定性编译、两侧校验和 Qt 原子提交构成，核心业务目标是让有效布局实际应用，保护既有组件状态，并对无法安全执行的请求给出明确反馈。

改造前真实复验完成全部 140 条请求和 Qt 重放。85 条允许类均生成合法原模型计划并实际渲染，其中 60 条明确布局的目标全部满足其结构或增删约束。55 条拒绝准确且下游零调用。冻结 oracle 总通过 138/140（98.57%），两个未通过样本的业务目标正确，明确/模糊类别标注存在待评审的边界问题。该轮经用户评审确认验收通过，保留可靠性修正。

## 组件模块化离线验收（2026-12-22）

回滚点为 `255f1f0cb340de2434ed5778f6e79734588b1ba8`，改造前源码、原 Catalog、语料摘要和布局 Fixture 保存在 [Git 回滚分支](https://github.com/andyChou0094/A2UI-Qt-Demo/tree/codex/widget-integration-baseline)。改造前依赖环境复验 Backend 87/87、24/24，GCC 9.3.0 前端从源码重建后 12/12。

| 验证目标 | 结果 |
|---|---|
| Linux Backend 单元 / 集成 | 93/93、29/29（代码审查后复验） |
| Qt 5.12.8 双 GCC CTest | GCC 7.3.0、9.3.0 各 15/15，frontend 各 13/13 |
| 原五组件冻结统一合同与 140 条受控假回包 | 24/24、140/140 |
| 原真实回包完整离线重放 | 138/140，复现 PIC-057 与 PIC-080 类别差异；三条历史故障 3/3 |
| 新监测类型 HTTP 与真实 Qt 编排 | 9/9，含单实例、禁用计算组件、未知类型和告警 Action 拒绝 |
| 模块装配、真实本地 HTTP、预设与缩放 | 22/22 截图冒烟；100/125/150% 分别通过卡片及内部控件不重叠、可滚动可达检查 |
| Ubuntu 标准 GCC 9.3.0 预检、启动探针及生命周期、源码策略、生成物检查、OpenSpec strict | 均通过 |

原冻结 oracle、历史语料和真实 Provider 结果保留。140 条受控假回包使用历史已保存的模型 envelope，PIC-057 与 PIC-080 的元数据按原明确布局 oracle 构造为 `layout`，完整计划和判分不变；另行重放所有 140 条原真实 envelope 得到历史结果 138/140。未调用真实 Provider，新增监测语料为独立离线合同证据。

本轮完整代码审查发现并修复了工厂误销毁、非 GUI 线程/重入应用、过期候选、监测重启、计算写入归属、畸形文档校验及可扩展组件 ID 等问题。新增的检查记录直接工厂及遗留 Adapter 通过独立接入认证，详见[代码审查报告](widget-integration-review.md)。

评测数据位于 [widget-integration](evaluation-data/widget-integration/)，截图与运行摘要位于 [artifacts/widget-integration](../artifacts/widget-integration/)。已有 Qt 工具链容器 Python 缺少 FastAPI 的依赖用例仍按原约定跳过，完整 Backend 测试使用独立 Linux Python 环境。

## 改造前验证覆盖

| 业务验证目标 | 验证方式 | 结果 |
|---|---|---|
| 封闭意图元数据、LayoutPlan、稳定 ID、SurfaceSpec | Backend unit | 87/87 |
| 真实 HTTP 合同、增删、2:1 权重、业务记录 CRUD 与文档回环 | Backend integration | 24/24 |
| 双 GCC 下 Qt 校验、WidgetRegistry、状态复用、Reconciliation 及完整 CTest | GCC 7.3.0、9.3.0 各自验证 | 各 14/14（frontend 各 12/12） |
| 故障不破坏页面、越界拒绝、合法模糊备用 | 24 条统一合同、五类 HTTP/Qt 定向重放、三条历史故障注入 | 24/24、10/10、3/3 |
| 源码及规范一致性 | 源码策略、OpenSpec strict | 通过 |
| 真实模型意图、安全拒绝、对象状态与时延 | 固定语料 `/compose` + Qt 重放 | 详见下节 |

双 GCC 构建使用 Qt 5.12.8、C++14、ABI=1。旧容器 Python 缺少 FastAPI 的依赖测试按既有约定跳过，完整 Backend 测试在独立依赖环境全部执行。上一轮标准构建目录预检、Ubuntu 生命周期、固定 seed 合法 Surface 25/25、五类代表页面三档缩放冒烟 15/15 作为兼容性证据保留。

## 真实 Provider 与 Qt 联合评测

### 语料和判定依据

[冻结语料 v1](../shared/evaluation/provider-intent-coverage-v1.json) 包含 140 条合成自然语言 Prompt，覆盖 50 个历史 PB、17 个 UC 来源 ID（2 个重复输入合并后共 65 个独立历史输入）及 75 条新增输入。每条记录含 fixture、Catalog、表达标签与独立 oracle，分母和[语料摘要](../shared/evaluation/provider-intent-coverage-v1.sha256)固定。

测试真实 `/compose`，记录模型输出、阶段调用和 HTTP 回包，再经真实 CompositionClient、HostShell 和 Qt Renderer 重放。

| 类别 | 当前冻结 oracle 的判定 |
|---|---|
| 明确布局（60） | 原模型计划合法、实际增删/相对关系/稳定 ID 满足约束、Qt 提交成功、`intentKind=layout` 且无模糊成功提示 |
| 模糊布局（25） | 可渲染的合法计划或满足安全合同的非空业务备用布局。接受受控提示，允许等价解释 |
| 能力越界（25）、未注册组件（15）、非编排（15） | 稳定拒绝类别与错误码、无 Surface、Parser/Compiler/Renderer 零调用、Qt 页面和状态保护 |

DSL 合法率衡量计划合同。业务语义满足检查用户明确表达的组件、数量、关系等约束。精确类别匹配与冻结 oracle 总通过率分别报告。语义 no-op 仅在用户要求实际变化却返回等价结构时构成明确布局失败。

### Provider 输出可靠性真实复验

当前独立报告为 [provider-output-reliability-real-results.json](provider-output-reliability-real-results.json)，run ID `intent-reliability-20261220T232603Z`，2026-12-21 07:26–07:32 串行执行 140 次请求。代码基线提交 `ea8f22e`，运行前已同步 GitHub。报告保存冻结语料、oracle、Prompt、配置及实现摘要、逐请求模型响应和 Qt 结果。完整审计经当前密钥和敏感字段扫描通过。

实际发送模型名 `deepseek-flash`、`response_format=json_object`、`temperature=0`、timeout 90 秒。140 次返回模型名均为 `deepseek-flash`，精确 checkpoint 未提供。`thinking`、`reasoning_effort` 未显式设置，按照供应商文档，Flash 1214 默认开启思考模式、默认推理强度 high，temperature 在该模式下不控制实际采样。旧 `deepseek-v4-flash` 已兼容转接新版本，故模型别名迁移无法单独解释效果差异。官方依据见[更新日志](https://api-docs.deepseek.com/updates/)、[模型列表](https://api-docs.deepseek.com/quick_start/pricing/)、[Thinking Mode](https://api-docs.deepseek.com/guides/thinking_mode/)。

| 固定类别 | 通过/分母 | HTTP p50（秒） |
|---|---:|---:|
| 明确布局 | 58/60 | 2.396 |
| 模糊布局 | 25/25 | 3.492 |
| 能力越界 | 25/25 | 0.869 |
| 未注册组件 | 15/15 | 0.997 |
| 闲聊或非编排 | 15/15 | 0.530 |
| **合计** | **138/140** | **1.726** |

| 当前关键结果 | 实测 |
|---|---:|
| 原模型合法计划、成功候选 Qt 渲染 | 85/85、85/85 |
| 明确业务布局实际语义满足 | 60/60 |
| 安全拒绝正确且下游零调用 | 55/55 |
| HTTP 422 页面保护 | 55/55 |
| Qt 业务状态、主题、按钮和诊断 | 140/140 |
| 精确类别匹配 | 134/140 |
| 备用尝试/成功/空业务跳过（真实） | 0/0/0 |
| 模糊语义 no-op / 明确语义 no-op 失败 | 3/25、0/60 |
| LLM / Parser / Compiler / Renderer 调用 | 140 / 85 / 85 / 85 |

空业务布局备用跳过另由历史故障注入验证：HTTP 422，保持空页面、主题和按钮状态。所有请求均只进行一次模型调用。

### 对照首轮与已修复问题

首轮真实报告 [provider-intent-coverage-v1-real-results.json](provider-intent-coverage-v1-real-results.json)（`intent-real-20261218T144230Z`）与本轮使用相同 140 条冻结 oracle，均通过 138/140。关键改善如下。

| 指标 | 首轮 | 当前 |
|---|---:|---:|
| 原模型计划合法率 | 82/85（96.47%） | 85/85（100%） |
| 明确业务布局实际语义满足 | 58/60 | 60/60 |
| 意外 HTTP 422（明确布局） | 2/60 | 0/60 |
| 模糊备用尝试/成功 | 1/1 | 0/0 |
| 模糊语义 no-op | 8/25 | 3/25 |
| 正确拒绝 / 实际 Qt 渲染 | 55/55、83/83 | 55/55、85/85 |
| HTTP p50 / p95 / max（秒） | 2.222 / 8.300 / 18.604 | 1.726 / 8.281 / 22.373 |
| HTTP 平均 / 串行合计（秒） | 3.399 / 475.89 | 2.685 / 375.96 |

本轮 LLM p50/p95/max 为 1.721/8.277/22.368 秒，HTTP + Qt 为 1.778/8.334/22.426 秒。最长请求为 PIC-038。中位响应下降约 22.3%，最长响应增加。两轮均无真实模型传输或超时错误。结果为单次实测，尚未建立重复采样下的稳定概率或生产时延保证。

<a id="eval-04统一模型输出字段和布局属性错误"></a>

| 首轮观察 | 当前结果 |
|---|---|
| PIC-028 把 Column 当作 existing 业务叶 | 原模型生成 layout Column，创建两个独立 Calculator |
| PIC-038 将 `allow/layout` 拼接进 intentKind | 输出 `layout`，NotePad 置顶并保留业务 ID |
| PIC-123 以 `gap=16` 产生非法计划并备用为空布局 | `gap=medium`，原模型生成含 Calculator 的五组件工作区 |

三条问题本轮均取得合规原模型目标并通过 Qt。历史非法响应注入继续在原阶段受控拦截，其中 PIC-123 跳过空业务备用。

### 当前待评审的分类边界

| 样本 | 业务目标及实测 | 冻结判分原因 |
|---|---|---|
| PIC-057「添加一块独立的时钟区域」 | 新增 Clock，保留现有组件，Qt 渲染成功 | 数据标注 `layout`，模型给出 `ambiguous_layout` |
| PIC-080「再来一个本地笔记，老笔记那份别动」 | 保留原 NotePad，新增独立 NotePad，Qt 渲染成功 | 数据标注 `layout`，模型给出 `ambiguous_layout` |

两个请求明确了业务组件与增量，但将摆放位置留给模型。把它们归为模糊布局也有合理依据，说明固定标注与判分需要区分业务目标明确程度和布局位置明确程度。当前仍按原冻结 oracle 保存 138/140，保持历史比较可复核。暂停语料、oracle 更新及重新评测，已纳入[后续扩展方向](evolution-and-scaling-plan.md#三意图与布局语义的评测闭环)。

### 本轮验收结论

原冻结自动验收目标要求五类 oracle 全部通过且三个针对性问题获得合规原模型结果。本轮离线和三个针对性问题均通过，真实 oracle 为 138/140，原始报告 `enablementGatePassed=false`。2026-12-21 用户确认两个分类差异的业务目标合理且实际满足，批准本轮变更验收通过并归档。保留已验证的修正、原始报告与固定分母，数据集分类边界和重新评测转入后续扩展方向。

## 重要历史证据

历史记录为当前设计提供缺陷复现和比较基线，报告按各自当时的合同解释。

| 证据 | 价值 |
|---|---|
| [七场景报告](llm-acceptance-results.json)（2026-08-21，7/7） | 基本布局、稳定 ID 与一条能力拒绝的早期 smoke |
| [50 样本报告](provider-baseline-results.json)（2026-08-21，40 份合法 Surface） | PB-048 证明合法性与意图满足存在差异， 样式请求曾返回等价合法布局。当前统一元数据门控已正确拒绝。PB-008 传输失败，PB-049 历史长尾 68.483 秒，为错误归因与时延治理提供依据。40/50 是合法 Surface 数量 |
| [统一合同离线回归](composition-regression-v2-results.json) 与 [首轮五类 HTTP/Qt 回归](provider-intent-coverage-v1-results.json) | 已知语义、协议和模型输出错误的可复现输入。本轮历史故障回归另存于真实报告 |

旧记录与派生文件的复用入口见[评测数据索引](evaluation-data/README.md)。

## 复现入口

具备完整 Backend 依赖和[工具链矩阵](toolchain-matrix.md)后，可执行不调用真实 Provider 的验证命令。

```bash
python3 -m unittest discover -s backend/tests/unit -v
python3 -m unittest discover -s backend/tests/integration -v
pwsh ./tools/build-matrix.ps1
python3 scripts/check_source_policy.py
openspec validate --specs --strict
python3 scripts/run_composition_regression.py --source-sample PB-048
python3 scripts/run_composition_regression.py --output /tmp/composition-regression.json
```

五类离线及当前历史故障 HTTP/Qt 重放（构建目录要对应当前源码）：

```bash
qt_replay_command="docker run --rm -v '$PWD:/workspace' -v /tmp:/tmp \
  -e A2UI_REPLAY_INPUT -e A2UI_REPLAY_OUTPUT a2ui-qt-toolchain:gcc-9.3.0 \
  /workspace/build-gcc-9.3.0/tests/a2ui_test_surface_batch_rendering replayHttpResults"
python3 scripts/run_composition_regression.py \
  --corpus shared/evaluation/provider-intent-coverage-v1.json \
  --qt-replay-command "$qt_replay_command" --output /tmp/intent-offline.json
```

组件模块化的完整离线重放在上述命令增加 `--full-offline`；新监测语料使用 `python3 scripts/run_monitoring_composition.py --qt-replay-command "$qt_replay_command" --output /tmp/monitoring-offline.json`。真实本地模块装配与截图使用 `scripts/run_widget_profile_smoke.py --qt <ELF> --runtime <Qt运行目录> --output <证据目录>`。

真实 runner 使用同一入口和本地 Provider 配置，额外要求 `--real --confirm-real-provider --max-real-requests 140`、独立 `--run-id` 和新输出文件。此次数据集重新评审及新增真实请求暂缓。命令用于记录实验方法。

## 证据边界与后续方向

目前证据支持 Demo 范围内的合法编排、状态保留与安全拒绝。五类样本和两次单轮真实运行尚未覆盖真实存量组件、生产权限、多用户并发及长期时延分布。当前完整合规性和业务语义表现支持保留本轮方案。已确认的开发安排见[当前开发任务清单](current-development-tasks.md)，评测判据及数据集的进一步优化保留于[后续扩展方向](evolution-and-scaling-plan.md)。
