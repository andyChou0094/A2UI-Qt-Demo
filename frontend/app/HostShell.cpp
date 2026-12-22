#include "HostShell.h"

#include "CompositionClient.h"
#include "SurfaceDocumentClient.h"
#include "SurfaceRenderer.h"

#include <QFile>
#include <QApplication>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSplitter>
#include <QStringList>
#include <QStyle>
#include <QVBoxLayout>

namespace {

QString chineseDiagnostic(const QString &code, const QString &message)
{
    if (code == QStringLiteral("unsupported_capability")) {
        QString capability = QStringLiteral("该能力");
        if (message.contains(QStringLiteral("appearance.style"))) {
            capability = QStringLiteral("颜色、字体或 QSS 样式能力");
        } else if (message.contains(QStringLiteral("behavior.action"))) {
            capability = QStringLiteral("Action 或交互行为能力");
        } else if (message.contains(QStringLiteral("code.modify"))) {
            capability = QStringLiteral("代码或脚本修改能力");
        } else if (message.contains(QStringLiteral("data.request"))) {
            capability = QStringLiteral("外部数据请求能力");
        }
        return QStringLiteral("当前仅支持已注册组件的受控排列组合；%1暂不支持，界面与宿主主题均未更改。")
            .arg(capability);
    }
    if (message.startsWith(QStringLiteral("No usable layout was generated"))) {
        return QStringLiteral("本次未生成可用布局，当前页面已保留；请指定已注册组件及具体布局方向后重试。");
    }
    if (code == QStringLiteral("catalog_mismatch")) {
        return QStringLiteral("前后端组件 Catalog 不一致，请重新检查启用配置。");
    }
    if (code == QStringLiteral("stale_layout")) {
        return QStringLiteral("布局请求已过期，当前有效页面已保留。");
    }
    if (code == QStringLiteral("unsupported_layout")) {
        return QStringLiteral("当前宿主只支持 Row 与 Column 以及受控的间距、对齐和宽度比例；Grid、Dock、Splitter、Wrap、Overlay 与响应式布局暂不支持，已保留最后有效界面。");
    }
    if (code == QStringLiteral("unknown_component")) {
        return QStringLiteral("请求包含未注册组件，请选择当前已注册组件。当前页面已保留。");
    }
    if (code == QStringLiteral("non_layout_request")) {
        return QStringLiteral("当前入口用于排列和增删业务组件，请描述想调整的组件及位置。");
    }
    if (code == QStringLiteral("invalid_layout_plan") || code == QStringLiteral("invalid_surface")
            || code == QStringLiteral("invalid_compiled_surface")) {
        return QStringLiteral("布局未通过校验，当前页面已保留；请使用已注册组件并明确方向或比例后重试。");
    }
    if (code == QStringLiteral("intent_uncertain")) {
        return QStringLiteral("当前请求无法可靠转换为受控布局，未自动修改页面；请改写为已注册组件的增删、排列、Row/Column、间距、对齐或宽度比例请求。");
    }
    if (code == QStringLiteral("timeout")) {
        return QStringLiteral("本地服务响应超时，已保留最后有效界面。");
    }
    if (code == QStringLiteral("invalid_surface_document")) {
        return QStringLiteral("DSL 文档未通过校验，已保留最后有效界面。");
    }
    if (code == QStringLiteral("llm_unavailable")) {
        return QStringLiteral("尚未配置可用的 Provider，当前界面保持不变。");
    }
    if (code == QStringLiteral("invalid_request")) {
        return QStringLiteral("请输入明确的编排要求后重试。");
    }
    if (code == QStringLiteral("configuration_error")) {
        return QStringLiteral("本地服务配置无效，当前界面保持不变。");
    }
    if (code == QStringLiteral("llm_provider_error")) {
        return QStringLiteral("Provider 调用失败，已保留最后有效界面。");
    }
    if (message.contains(QStringLiteral("timed out"), Qt::CaseInsensitive)) {
        return QStringLiteral("请求超时，已保留最后有效数据。");
    }
    return QStringLiteral("操作未完成，已保留最后有效界面；可展开查看原始诊断。");
}

QByteArray defaultSurfaceResource()
{
    const QString configured = qEnvironmentVariable("A2UI_DEFAULT_SURFACE_PATH");
    const QString preset = qApp->property("a2ui.defaultPreset").toString();
    const QString resource = preset.isEmpty() ? QStringLiteral(":/a2ui/default-surface.json")
        : QStringLiteral(":/a2ui/presets/%1.json").arg(preset);
    QFile file(configured.isEmpty() ? resource : configured);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

namespace a2ui {

HostShell::HostShell(const WidgetRegistry &registry, QWidget *parent)
    : HostShell(registry, SurfaceValidator(), parent)
{}

HostShell::HostShell(const WidgetRegistry &registry, const SurfaceValidator &validator, QWidget *parent)
    : QWidget(parent),
      statusSummary_(new QLabel(QStringLiteral("等待首次有效 Surface"), this)),
      diagnosticsToggle_(new QPushButton(QStringLiteral("展开诊断详情"), this)),
      promptInput_(new QLineEdit(this)),
      composeButton_(new QPushButton(QStringLiteral("开始编排"), this)),
      importButton_(new QPushButton(QStringLiteral("导入 DSL"), this)),
      exportButton_(new QPushButton(QStringLiteral("导出 DSL"), this)),
      restoreDefaultButton_(new QPushButton(QStringLiteral("恢复默认排版"), this)),
      progressLabel_(new QLabel(QStringLiteral("就绪"), this)),
      surfaceMetadata_(new QLabel(QStringLiteral("DYNAMIC SURFACE · 尚未加载"), this)),
      workspaceSplitter_(new QSplitter(Qt::Horizontal, this)),
      surfaceScrollArea_(new QScrollArea(this)),
      surfaceHost_(new QWidget),
      statusPanel_(new QPlainTextEdit(this)),
      renderer_(0),
      compositionClient_(0),
      surfaceDocumentClient_(0)
{
    setObjectName(QStringLiteral("hostShell"));
    setWindowTitle(QStringLiteral("A2UI 动态工作台"));
    promptInput_->setPlaceholderText(QStringLiteral("描述组件的增删与排列"));
    promptInput_->setObjectName(QStringLiteral("promptInput"));
    composeButton_->setObjectName(QStringLiteral("composeButton"));
    importButton_->setObjectName(QStringLiteral("importSurfaceButton"));
    exportButton_->setObjectName(QStringLiteral("exportSurfaceButton"));
    restoreDefaultButton_->setObjectName(QStringLiteral("restoreDefaultButton"));
    exportButton_->setEnabled(false);
    progressLabel_->setObjectName(QStringLiteral("compositionProgress"));
    progressLabel_->setProperty("statusKind", QStringLiteral("ready"));
    statusSummary_->setObjectName(QStringLiteral("diagnosticSummary"));
    statusSummary_->setWordWrap(true);
    diagnosticsToggle_->setObjectName(QStringLiteral("diagnosticsToggle"));
    diagnosticsToggle_->setCheckable(true);
    surfaceMetadata_->setObjectName(QStringLiteral("surfaceMetadata"));

    surfaceScrollArea_->setObjectName(QStringLiteral("mainSurfaceScrollArea"));
    surfaceScrollArea_->setWidgetResizable(true);
    surfaceScrollArea_->setWidget(surfaceHost_);
    statusPanel_->setObjectName(QStringLiteral("statusPanel"));
    statusPanel_->setReadOnly(true);
    statusPanel_->setMaximumBlockCount(200);
    statusPanel_->setMaximumHeight(160);
    statusPanel_->setVisible(false);
    statusPanel_->setPlaceholderText(QStringLiteral("诊断信息"));

    QWidget *control = new QWidget(workspaceSplitter_);
    control->setObjectName(QStringLiteral("workspaceControlPane"));
    QLabel *title = new QLabel(QStringLiteral("A2UI 动态工作台"), control);
    title->setObjectName(QStringLiteral("workspaceTitle"));
    QLabel *description = new QLabel(
        QStringLiteral("编排、校验与管理当前 SurfaceSpec"), control);
    description->setObjectName(QStringLiteral("consoleDescription"));
    description->setWordWrap(true);
    QVBoxLayout *controlLayout = new QVBoxLayout(control);
    controlLayout->addWidget(title);
    controlLayout->addWidget(description);
    controlLayout->addWidget(promptInput_);
    controlLayout->addWidget(composeButton_);
    controlLayout->addWidget(progressLabel_);
    QHBoxLayout *documentActions = new QHBoxLayout;
    documentActions->addWidget(importButton_);
    documentActions->addWidget(exportButton_);
    controlLayout->addLayout(documentActions);
    controlLayout->addWidget(restoreDefaultButton_);
    controlLayout->addStretch(1);
    controlLayout->addWidget(statusSummary_);
    controlLayout->addWidget(diagnosticsToggle_);
    controlLayout->addWidget(statusPanel_);

    QWidget *stage = new QWidget(workspaceSplitter_);
    stage->setObjectName(QStringLiteral("surfaceStage"));
    QVBoxLayout *stageLayout = new QVBoxLayout(stage);
    stageLayout->addWidget(surfaceMetadata_);
    stageLayout->addWidget(surfaceScrollArea_, 1);

    control->setMinimumWidth(260);
    stage->setMinimumWidth(360);
    workspaceSplitter_->addWidget(control);
    workspaceSplitter_->addWidget(stage);
    workspaceSplitter_->setStretchFactor(0, 0);
    workspaceSplitter_->setStretchFactor(1, 1);
    workspaceSplitter_->setSizes(QList<int>() << 280 << 620);
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(workspaceSplitter_);

    renderer_ = new SurfaceRenderer(surfaceHost_, &registry, validator);
    workspace_ = new WorkspaceController(renderer_);
    surfaceHost_->layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);
    const CompositionClientConfig config = CompositionClientConfig::fromApplication();
    compositionClient_ = new CompositionClient(config, *workspace_, this);
    surfaceDocumentClient_ = new SurfaceDocumentClient(config, this);

    connect(diagnosticsToggle_, &QPushButton::toggled, this, [this](bool expanded) {
        statusPanel_->setVisible(expanded);
        diagnosticsToggle_->setText(expanded
            ? QStringLiteral("折叠诊断详情") : QStringLiteral("展开诊断详情"));
    });
    connect(composeButton_, &QPushButton::clicked, this, [this]() {
        if (operationPending_) return;
        if (workspace_->currentSurface().isEmpty()) {
            setConsoleState(QStringLiteral("error"), QStringLiteral("无法请求"));
            appendDiagnostic(QStringLiteral("请先应用一个初始界面。"),
                             QStringLiteral("missing_initial_surface"),
                             QStringLiteral("Current Surface is empty"));
            return;
        }
        setConsoleState(QStringLiteral("busy"), QStringLiteral("请求中…"));
        setDocumentButtonsEnabled(false);
        if (!compositionClient_->compose(promptInput_->text(), workspace_->currentSurface())) {
            setDocumentButtonsEnabled(true);
        }
    });
    connect(compositionClient_, &CompositionClient::compositionCandidate, this,
            [this](const QByteArray &surface, const QString &notice, quint64 identity, quint64 revision) {
        QElapsedTimer timer;
        timer.start();
        const SurfaceApplyResult result = workspace_->submit(surface, QStringLiteral("模型"),
                                                              {identity, revision});
        compositionClient_->reportCandidateResult(surface, notice, result, timer.elapsed());
    });
    connect(compositionClient_, &CompositionClient::compositionApplied,
            this, [this](const QByteArray &surfaceJson) {

        updateSurfaceMetadata(surfaceJson, QStringLiteral("模型"), QStringLiteral("已应用"));
        setConsoleState(QStringLiteral("success"), QStringLiteral("编排成功"));
        setDocumentButtonsEnabled(true);
        appendDiagnostic(QStringLiteral("编排目标已校验并应用。"), QString(), QString());
    });
    connect(compositionClient_, &CompositionClient::compositionNotice,
            this, [this](const QString &code) {
        const QString message = code == QStringLiteral("ambiguous_layout_fallback")
            ? QStringLiteral("需求尚不明确，已使用当前合法布局；请补充具体组件及方向。")
            : QStringLiteral("已应用可用布局；如需精确调整，可补充组件名称、位置或比例。");
        appendDiagnostic(message, code, QString());
    });
    connect(compositionClient_, &CompositionClient::compositionFailed,
            this, [this](const QString &code, const QString &message) {
        setDocumentButtonsEnabled(true);
        if (code == QStringLiteral("stale_layout")) {
            appendDiagnostic(chineseDiagnostic(code, message), code, message, false);
            return;
        }
        setConsoleState(QStringLiteral("error"), QStringLiteral("编排失败"));
        appendDiagnostic(chineseDiagnostic(code, message), code, message);
    });
    connect(surfaceDocumentClient_, &SurfaceDocumentClient::candidateReady, this,
            [this](const QString &operation, const QByteArray &surfaceJson, quint64 identity, quint64 revision) {
        if (workspace_->isCurrent({identity, revision})) {
            const bool importing = operation == QStringLiteral("import");
            applySurfaceWithSource(surfaceJson, importing ? QStringLiteral("导入") : QStringLiteral("默认"),
                                   importing ? QStringLiteral("导入成功") : QStringLiteral("已恢复默认"));
        } else {
            appendDiagnostic(QStringLiteral("文档请求已过期"), QStringLiteral("stale_layout"), QString(), false);
        }
        setDocumentButtonsEnabled(true);
    });
    connect(surfaceDocumentClient_, &SurfaceDocumentClient::exportReady,
            this, [this](const QByteArray &bytes, const QString &) {
        if (documentRevision_ != workspace_->revision()) {
            pendingExportPath_.clear();
            setDocumentButtonsEnabled(true);
            appendDiagnostic(QStringLiteral("导出请求已过期"), QStringLiteral("stale_layout"), QString(), false);
            return;
        }
        QSaveFile file(pendingExportPath_);
        const bool opened = !pendingExportPath_.isEmpty() && file.open(QIODevice::WriteOnly);
        const bool written = opened && file.write(bytes) == bytes.size();
        const bool committed = written && file.commit();
        setDocumentButtonsEnabled(true);
        if (committed) {
            setConsoleState(QStringLiteral("success"), QStringLiteral("导出成功"));
            appendDiagnostic(QStringLiteral("当前 DSL 已原子写入目标文件。"), QString(), QString());
        } else {
            if (opened && !committed) {
                file.cancelWriting();
            }
            setConsoleState(QStringLiteral("error"), QStringLiteral("导出失败"));
            appendDiagnostic(QStringLiteral("目标文件无法完整写入，当前界面保持不变。"),
                             QStringLiteral("surface_export_write_failed"), file.errorString());
        }
        pendingExportPath_.clear();
    });
    connect(surfaceDocumentClient_, &SurfaceDocumentClient::documentFailed,
            this, [this](const QString &operation, const QString &code, const QString &message) {
        setDocumentButtonsEnabled(true);
        if (documentRevision_ != workspace_->revision()) {
            pendingExportPath_.clear();
            appendDiagnostic(QStringLiteral("文档请求已过期"), QStringLiteral("stale_layout"), message, false);
            return;
        }
        setConsoleState(QStringLiteral("error"), operation == QStringLiteral("export")
                        ? QStringLiteral("导出失败") : QStringLiteral("文档操作失败"));
        appendDiagnostic(chineseDiagnostic(code, message), code, message);
        pendingExportPath_.clear();
    });
    connect(importButton_, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("导入 SurfaceSpec DSL"), QString(), QStringLiteral("JSON 文件 (*.json)"));
        if (path.isEmpty()) {
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024) {
            appendDiagnostic(QStringLiteral("无法读取 DSL，或文件超过 64 KiB。"),
                             QStringLiteral("invalid_surface_document"), file.errorString());
            return;
        }
        importSurfaceDocument(file.readAll());
    });
    connect(exportButton_, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getSaveFileName(
            this, QStringLiteral("导出 SurfaceSpec DSL"), QStringLiteral("surface-main.json"),
            QStringLiteral("JSON 文件 (*.json)"));
        if (!path.isEmpty()) {
            exportCurrentSurface(path);
        }
    });
    connect(restoreDefaultButton_, &QPushButton::clicked,
            this, [this]() { restoreDefaultSurface(); });
    setTabOrder(promptInput_, composeButton_);
    setTabOrder(composeButton_, importButton_);
    setTabOrder(importButton_, exportButton_);
    setTabOrder(exportButton_, restoreDefaultButton_);
    setTabOrder(restoreDefaultButton_, diagnosticsToggle_);
}

HostShell::~HostShell()
{
    delete compositionClient_;
    delete surfaceDocumentClient_;
    delete workspace_;
    delete renderer_;
}

SurfaceApplyResult HostShell::applySurface(const QByteArray &surfaceJson)
{
    return applySurfaceWithSource(surfaceJson, QStringLiteral("默认"), QStringLiteral("界面已就绪"));
}

SurfaceApplyResult HostShell::applySurfaceWithSource(const QByteArray &surfaceJson,
                                                     const QString &source,
                                                     const QString &successText)
{
    const SurfaceApplyResult result = workspace_->apply(surfaceJson, source);
    if (result.applied) {

        updateSurfaceMetadata(workspace_->currentSurface(), source, QStringLiteral("已应用"));
        setConsoleState(QStringLiteral("success"), successText);
        exportButton_->setEnabled(!operationPending_);
        appendDiagnostic(QStringLiteral("界面已成功应用。"), QString(), QString());
    } else {
        setConsoleState(QStringLiteral("error"), QStringLiteral("界面无效"));
        appendDiagnostic(QStringLiteral("界面校验失败，已保留最后有效界面。"),
                         QStringLiteral("invalid_surface"),
                         result.diagnostics.join(QStringLiteral("\n")));
    }
    return result;
}

bool HostShell::importSurfaceDocument(const QByteArray &document)
{
    if (operationPending_ || !importButton_->isEnabled()) return false;
    documentRevision_ = workspace_->revision();
    setConsoleState(QStringLiteral("busy"), QStringLiteral("正在校验导入…"));
    setDocumentButtonsEnabled(false);
    return surfaceDocumentClient_->importDocument(document, workspace_->beginRequest());
}

bool HostShell::exportCurrentSurface(const QString &targetPath)
{
    if (operationPending_ || !exportButton_->isEnabled() || targetPath.isEmpty() || workspace_->currentSurface().isEmpty()) {
        return false;
    }
    pendingExportPath_ = targetPath;
    documentRevision_ = workspace_->revision();
    setConsoleState(QStringLiteral("busy"), QStringLiteral("正在复核导出…"));
    setDocumentButtonsEnabled(false);
    return surfaceDocumentClient_->exportDocument(workspace_->currentSurface());
}

bool HostShell::restoreDefaultSurface()
{
    const QByteArray document = defaultSurfaceResource();
    if (document.isEmpty()) {
        appendDiagnostic(QStringLiteral("默认排版资源不可用，当前界面保持不变。"),
                         QStringLiteral("default_surface_unavailable"), QString());
        return false;
    }
    return applySurfaceWithSource(document, QStringLiteral("默认"),
                                  QStringLiteral("已恢复默认")).applied;
}

void HostShell::updateSurfaceMetadata(const QByteArray &surfaceJson,
                                      const QString &source, const QString &state)
{
    const QJsonObject document = QJsonDocument::fromJson(surfaceJson).object();
    surfaceMetadata_->setText(QStringLiteral("布局 %1 · %2 个节点 · 来源：%3 · %4 · v%5")
        .arg(document.value(QStringLiteral("surfaceId")).toString())
        .arg(document.value(QStringLiteral("nodes")).toArray().size())
        .arg(source, state).arg(workspace_->revision()));
}

void HostShell::setDocumentButtonsEnabled(bool enabled)
{
    operationPending_ = !enabled;
    composeButton_->setEnabled(enabled);
    importButton_->setEnabled(enabled);
    restoreDefaultButton_->setEnabled(enabled);
    exportButton_->setEnabled(enabled && !workspace_->currentSurface().isEmpty());
}

QLineEdit *HostShell::promptInput() const { return promptInput_; }
QPushButton *HostShell::composeButton() const { return composeButton_; }
QLabel *HostShell::progressLabel() const { return progressLabel_; }
QLabel *HostShell::statusSummary() const { return statusSummary_; }
QPushButton *HostShell::diagnosticsToggle() const { return diagnosticsToggle_; }
QScrollArea *HostShell::surfaceScrollArea() const { return surfaceScrollArea_; }
QWidget *HostShell::surfaceHost() const { return surfaceHost_; }
QPlainTextEdit *HostShell::statusPanel() const { return statusPanel_; }
QPushButton *HostShell::importButton() const { return importButton_; }
QPushButton *HostShell::exportButton() const { return exportButton_; }
QPushButton *HostShell::restoreDefaultButton() const { return restoreDefaultButton_; }
QSplitter *HostShell::workspaceSplitter() const { return workspaceSplitter_; }
QLabel *HostShell::surfaceMetadata() const { return surfaceMetadata_; }
QByteArray HostShell::currentSurfaceJson() const { return workspace_->currentSurface(); }

void HostShell::setConsoleState(const QString &kind, const QString &text)
{
    progressLabel_->setProperty("statusKind", kind);
    progressLabel_->setText(text);
    progressLabel_->style()->unpolish(progressLabel_);
    progressLabel_->style()->polish(progressLabel_);
}

void HostShell::appendDiagnostic(const QString &summary, const QString &code,
                                 const QString &rawDiagnostic, bool updateSummary)
{
    if (updateSummary) statusSummary_->setText(summary);
    QStringList details;
    details << summary;
    if (!code.isEmpty()) {
        details << QStringLiteral("错误码：%1").arg(code);
    }
    if (!rawDiagnostic.isEmpty()) {
        details << QStringLiteral("原始诊断：%1").arg(rawDiagnostic);
    }
    statusPanel_->appendPlainText(details.join(QStringLiteral("\n")));
    diagnosticsToggle_->setProperty("hasDetails", !statusPanel_->toPlainText().isEmpty());
}

} // namespace a2ui
