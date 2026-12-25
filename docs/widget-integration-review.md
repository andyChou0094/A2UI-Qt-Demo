# 组件接入审查记录

本页保留 2026-12-22 [模块化变更](../openspec/changes/archive/2026-12-22-standardize-widget-integration/)中发现并修复的问题。当前装配入口和开发步骤见[接入指南](widget-integration-guide.md)。以下经验适合用于审查新增组件。

## 已修复问题与回归入口

| 失败场景 | 修复经验 | 测试入口 |
|---|---|---|
| 工厂借用活动 QWidget，暂存失败时误销毁原对象 | 工厂必须返回新实例。Registry 检查归属，Renderer 使用受保护指针 | [注册表](../tests/frontend/test_widget_registry.cpp) · [渲染器](../tests/frontend/test_surface_renderer.cpp) |
| 非 GUI 线程、重入提交或旧回包覆盖新布局 | 检查 GUI 线程、请求身份和基准版本。导出还要核对返回的布局 | [宿主](../tests/frontend/test_host_shell.cpp) · [文档客户端](../tests/frontend/test_surface_document_client.cpp) |
| 多个历史组件同时编辑一条记录，错误提示出现在另一实例 | 以请求 ID 和记录 ID 关联写反馈，避免同一记录发生冲突写入 | [计算服务](../tests/frontend/test_calculation_service.cpp) |
| 监测重启后旧版本更高、告警编号被复用 | 先区分数据源再比较版本。确认携带来源标识，取消查询前断开回调 | [模块测试](../tests/frontend/test_widget_modules.cpp) · [接口测试](../backend/tests/integration/test_widget_profiles.py) |
| 畸形文档导致校验异常，长类型名导致生成 ID 超长 | 校验字段类型、深度和文档大小，给 ID 数字后缀预留空间 | [布局文档](../backend/tests/integration/test_surface_documents_api.py) · [组件资产](../backend/tests/unit/test_widget_assets.py) |

## 证据边界

测试专用的检查记录模块证明直接工厂与薄 Adapter 均可接入，重排时保留草稿，移除后释放实例。它没有进入默认 Catalog。该实验不能证明任意遗留控件都支持嵌入，尤其需检查顶层窗口依赖、原生句柄和构造副作用。[模块化验收](verification-and-evaluation.md#组件模块化离线验收2026-12-22)保留当时的覆盖范围。
