# 原五组件兼容基线

冻结改造前的 Catalog、两份 Schema 及默认 Surface；历史语料继续保存在 `shared/evaluation/`，SHA256SUMS 记录其原始路径及摘要。

原依赖：a2ui_app_shell → a2ui_composition → a2ui_widgets → a2ui_services；DemoWidgetRegistration 位于 composition。Backend demo_app 直接管理计算 Router、SQLite Repository；Agent 单独运行。

Calculator 本地四则运算及成功结果持久化；CalculationHistory 最近 50 条记录、2 秒轮询、备注修改和删除；CalculationStats 摘要轮询；Clock 定时刷新；NotePad 本地草稿。原 Catalog 全部允许多实例。稳定 id/type 重排复用 QWidget。

基线执行：Backend unit 87/87 通过（包含共享 DSL 合同与评测 runner）；已有 GCC 9.3.0 构建的组件、Registry、Validator、Renderer 和重排 CTest 7/7 通过（offscreen）。未重新编译旧源码或调用真实 Provider。

回滚点独立源码复核：Linux Backend unit 87/87、integration 24/24；GCC 9.3.0 / Qt 5.12.8 从源码重新构建后 frontend CTest 12/12。真实 Provider 未重新调用。
