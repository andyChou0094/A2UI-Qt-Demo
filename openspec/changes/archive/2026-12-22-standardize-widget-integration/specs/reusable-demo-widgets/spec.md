## MODIFIED Requirements

### Requirement: 共享不透明的可嵌入 QWidget 实现
系统 SHALL 将 `Calculator`、`CalculationHistory`、`CalculationStats`、`Clock` 和 `NotePad` 实现为可嵌入、非顶层的 C++ QWidget 类，并由动态 Renderer 在不同合法 Surface 中使用相同的类，不得复制或改造它们的内部控件树。前述组件分别通过计算业务或本地工具模块按可信配置装配，既有类型和合法文档在对应模块启用时保持兼容，所有组件在布局中均为可选。

#### Scenario: 不同 Surface 使用相同实现
- **WHEN** 同一组件类型出现在默认、导入或模型编排的动态 Surface 中
- **THEN** 每个实例均由同一个已注册 C++ QWidget 类构造

#### Scenario: 仅启用本地工具模块
- **WHEN** 可信部署启用本地工具模块且禁用计算模块
- **THEN** Clock 和 NotePad 可独立运行，计算组件不可添加，通用工作台和布局校验持续可用

### Requirement: Calculator 创建持久化记录
Calculator SHALL 在本地计算成功后通过 `CalculationService` 创建包含 expression 和 result 的记录；若写入失败，Calculator SHALL 保留本地结果并显示失败状态，但 SHALL NOT 将其标记为已持久化。写入完成、失败及待处理状态 SHALL 关联发起操作的具体实例和请求，相同 Service 的并发写入不得串线。

#### Scenario: 成功计算并创建记录
- **WHEN** 用户通过预定义按钮完成一次有效四则运算且业务 API 可用
- **THEN** Calculator 显示结果并创建一条后端计算记录

#### Scenario: 写入失败保留本地结果
- **WHEN** 本地计算成功但创建记录请求超时或失败
- **THEN** Calculator 保留计算结果、显示持久化错误且后续仍可继续使用

#### Scenario: 两个 Calculator 同时提交并以相反顺序返回
- **WHEN** 两个独立实例分别创建计算记录，其中一个成功另一个失败
- **THEN** 各实例仅根据自身写入的结果更新保存状态，错误实例保留本地结果，成功记录可被历史查询取得

### Requirement: History 提供计算记录 CRUD
CalculationHistory SHALL 在启动时、每 2 秒和用户手动刷新时查询按创建时间倒序排列的最近 50 条记录，并 SHALL 支持通过预定义 PATCH 仅修改 note、通过预定义 DELETE 删除记录。刷新 SHALL 通过稳定记录 ID 识别当前选择，保留当前记录的未提交备注草稿；记录顺序变化、删除或读取错误不得导致草稿被错误提交到其他记录，过期读取不得覆盖更近的有效记录状态。

#### Scenario: 查询最近记录
- **WHEN** CalculationHistory 启动或轮询周期到达
- **THEN** 它通过 `GET /api/calculations?limit=50` 更新可见记录且不直接访问 SQLite

#### Scenario: 修改备注并删除记录
- **WHEN** 用户在 History 中保存备注后删除同一记录
- **THEN** 组件先调用 `PATCH /api/calculations/{id}` 更新 note，再调用 `DELETE /api/calculations/{id}` 删除记录

#### Scenario: 未提交草稿遇到记录列表刷新
- **WHEN** 用户修改选中记录的备注但未保存，此时新的计算记录导致列表重新排序
- **THEN** 仍按原记录 ID 选择并保留草稿；若原记录已不存在，给出相应提示且不将草稿错误用于其他记录
