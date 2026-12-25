#include "HostShell.h"
#include "../features/common/Icons.h"
#include <QTime>
#include <QTextBlock>
#include <QScrollBar>

#include "ComponentMarketPanel.h"
#include "CompositionClient.h"
#include "SurfaceCompileClient.h"
#include "SurfaceDocumentClient.h"
#include "SurfaceRenderer.h"

#include <QFile>
#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPen>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <functional>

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
    if (code == QStringLiteral("invalid_current_surface")) {
        return QStringLiteral("当前布局无效，未执行布局操作；已保留最后有效界面。");
    }
    if (code == QStringLiteral("invalid_layout_plan") || code == QStringLiteral("invalid_surface")
            || code == QStringLiteral("invalid_compiled_surface")) {
        return QStringLiteral("布局未通过校验，当前页面已保留；请使用已注册组件并明确方向或比例后重试。");
    }
    if (code == QStringLiteral("intent_uncertain")) {
        return QStringLiteral("当前请求无法可靠转换为受控布局，未自动修改页面；请改写为已注册组件的增删、排列、Row/Column、间距、对齐或宽度比例请求。");
    }
    if (code == QStringLiteral("composition_overloaded")) {
        return QStringLiteral("编排服务繁忙，请稍后重试；当前页面和业务状态已保留。");
    }
    if (code == QStringLiteral("timeout")) {
        return QStringLiteral("本地服务响应超时，请稍后重试；已保留最后有效界面。");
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
    if (code == QStringLiteral("compile_failed")) {
        return QStringLiteral("本地布局编译服务未完成请求，已保留最后有效界面。");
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

QLayout *cardHeader(QWidget *card)
{
    if (!card || !card->layout() || card->layout()->count() == 0) return 0;
    return card->layout()->itemAt(0)->layout();
}

} // namespace

namespace a2ui {

class LayoutDropOverlay : public QWidget
{
public:
    explicit LayoutDropOverlay(QWidget *parent)
        : QWidget(parent)
    {
        setAcceptDrops(true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setVisible(false);
    }

    void setDropHandler(std::function<void(const ComponentDragSource &, const LayoutDropTarget &)> handler)
    {
        dropHandler_ = handler;
    }

    void beginDrag(const QByteArray &surface, const QMap<QString, QRectF> &rects,
                   const ComponentDragSource &source)
    {
        surface_ = surface;
        nodeRects_ = rects;
        activeSource_ = source;
        active_ = true;
        targetValid_ = false;
        update();
        show();
    }

    void endDrag()
    {
        active_ = false;
        targetValid_ = false;
        hide();
        update();
    }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        ComponentDragSource source;
        QString diagnostic;
        if (!active_ || !event->mimeData()->hasFormat(ComponentDragSource::mimeType())
                || !ComponentDragSource::decode(event->mimeData()->data(ComponentDragSource::mimeType()),
                                                &source, &diagnostic)
                || !sameSource(source, activeSource_)) {
            event->ignore();
            return;
        }
        updateTarget(event->pos());
        event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        ComponentDragSource source;
        QString diagnostic;
        if (!active_ || !event->mimeData()->hasFormat(ComponentDragSource::mimeType())
                || !ComponentDragSource::decode(event->mimeData()->data(ComponentDragSource::mimeType()),
                                                &source, &diagnostic)
                || !sameSource(source, activeSource_)) {
            event->ignore();
            return;
        }
        updateTarget(event->pos());
        event->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        Q_UNUSED(event);
        targetValid_ = false;
        update();
    }

    void dropEvent(QDropEvent *event) override
    {
        ComponentDragSource source;
        QString diagnostic;
        if (!active_ || !event->mimeData()->hasFormat(ComponentDragSource::mimeType())
                || !ComponentDragSource::decode(event->mimeData()->data(ComponentDragSource::mimeType()),
                                                &source, &diagnostic)
                || !sameSource(source, activeSource_)) {
            event->ignore();
            return;
        }
        updateTarget(event->pos());
        if (!targetValid_ || !dropHandler_) {
            event->ignore();
            return;
        }
        const LayoutDropTarget target = target_;
        event->acceptProposedAction();
        dropHandler_(source, target);
        targetValid_ = false;
        update();
    }

    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event);
        if (!active_ || !targetValid_) {
            return;
        }
        const QRectF rect = nodeRects_.value(target_.nodeId);
        if (rect.isEmpty()) {
            return;
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor accent("#08756D");
        const QColor fill(8, 117, 109, 50);
        if (target_.kind == LayoutDropTarget::AppendToContainer) {
            painter.setPen(QPen(accent, 2, Qt::DashLine));
            painter.setBrush(fill);
            painter.drawRoundedRect(rect.adjusted(2, 2, -2, -2), 8, 8);
            return;
        }
        if (target_.kind == LayoutDropTarget::InsertBeforeLeaf
                || target_.kind == LayoutDropTarget::InsertAfterLeaf) {
            const bool row = target_.contextType == QStringLiteral("Row");
            const bool before = target_.kind == LayoutDropTarget::InsertBeforeLeaf;
            painter.setPen(QPen(accent, 4, Qt::SolidLine, Qt::RoundCap));
            if (row) {
                const qreal x = before ? rect.left() : rect.right();
                painter.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
                painter.setBrush(fill);
                painter.setPen(Qt::NoPen);
                const QRectF band = before ? QRectF(x - 4, rect.top(), 8, rect.height())
                                           : QRectF(x - 4, rect.top(), 8, rect.height());
                painter.drawRect(band);
            } else {
                const qreal y = before ? rect.top() : rect.bottom();
                painter.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
                painter.setBrush(fill);
                painter.setPen(Qt::NoPen);
                painter.drawRect(QRectF(rect.left(), y - 4, rect.width(), 8));
            }
            return;
        }
        const bool row = target_.contextType == QStringLiteral("Row");
        const bool before = target_.kind == LayoutDropTarget::WrapLeafBefore;
        painter.setPen(QPen(accent, 2, Qt::DashLine));
        painter.setBrush(fill);
        painter.drawRoundedRect(rect.adjusted(2, 2, -2, -2), 8, 8);
        painter.setPen(QPen(accent, 5, Qt::SolidLine, Qt::RoundCap));
        if (row) {
            const qreal y = before ? rect.top() : rect.bottom();
            painter.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        } else {
            const qreal x = before ? rect.left() : rect.right();
            painter.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
    }

private:
    static bool sameSource(const ComponentDragSource &left, const ComponentDragSource &right)
    {
        return left.kind == right.kind && left.type == right.type && left.id == right.id;
    }

    void updateTarget(const QPoint &position)
    {
        LayoutDropTarget target;
        QString diagnostic;
        targetValid_ = LayoutDropResolver::resolve(surface_, nodeRects_, QPointF(position),
                                                   activeSource_, &target, &diagnostic);
        if (targetValid_) {
            target_ = target;
        }
        update();
    }

    std::function<void(const ComponentDragSource &, const LayoutDropTarget &)> dropHandler_;
    QByteArray surface_;
    QMap<QString, QRectF> nodeRects_;
    ComponentDragSource activeSource_;
    LayoutDropTarget target_;
    bool targetValid_ = false;
    bool active_ = false;
};

HostShell::HostShell(const WidgetRegistry &registry, QWidget *parent)
    : HostShell(registry, SurfaceValidator(), parent)
{}

HostShell::HostShell(const WidgetRegistry &registry, const SurfaceValidator &validator, QWidget *parent)
    : HostShell(registry, validator, ComponentCatalog(), parent)
{}

HostShell::HostShell(const WidgetRegistry &registry, const SurfaceValidator &validator,
                     const ComponentCatalog &catalog, QWidget *parent)
    : QWidget(parent),
      statusSummary_(new QLabel(QStringLiteral("等待首次有效 Surface"), this)),
      diagnosticsToggle_(new QPushButton(QStringLiteral("诊断信息"), this)),
      promptInput_(new QLineEdit(this)),
      composeButton_(new QPushButton(QStringLiteral("开始编排"), this)),
      cancelComposeButton_(new QPushButton(QStringLiteral("终止编排"), this)),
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
      surfaceDocumentClient_(0),
      compileClient_(0),
      workspace_(0),
      validator_(validator),
      catalog_(catalog),
      marketPanel_(0),
      marketToggle_(0),
      layoutEditButton_(0),
      dropOverlay_(0),
      layoutDecorationTimer_(0)
{
    setObjectName(QStringLiteral("hostShell"));
    setWindowTitle(QStringLiteral("A2UI 动态工作台"));
    promptInput_->setAccessibleName(QStringLiteral("布局编排指令"));
    promptInput_->setPlaceholderText(QStringLiteral("描述你想要的布局…"));
    promptInput_->setClearButtonEnabled(true);
    statusSummary_->setTextFormat(Qt::PlainText);
    surfaceMetadata_->setTextFormat(Qt::PlainText);
    promptInput_->setObjectName(QStringLiteral("promptInput"));
    composeButton_->setObjectName(QStringLiteral("composeButton"));
    cancelComposeButton_->setObjectName(QStringLiteral("cancelComposeButton"));
    cancelComposeButton_->setProperty("danger", true);
    cancelComposeButton_->setIcon(QIcon(symbol(Glyph::Close, QColor("#A33141"), 14)));
    cancelComposeButton_->setIconSize(QSize(14, 14));
    cancelComposeButton_->setAccessibleName(QStringLiteral("终止当前 AI 编排"));
    cancelComposeButton_->setToolTip(QStringLiteral("停止等待并忽略本次 AI 编排结果"));
    cancelComposeButton_->setVisible(false);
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
    surfaceHost_->setObjectName(QStringLiteral("surfaceCanvas"));
    surfaceScrollArea_->setWidget(surfaceHost_);
    statusPanel_->setObjectName(QStringLiteral("statusPanel"));
    statusPanel_->setReadOnly(true);
    statusPanel_->setAccessibleName(QStringLiteral("诊断记录，最新在前"));
    statusPanel_->setUndoRedoEnabled(false);
    statusPanel_->setMinimumHeight(220);
    statusPanel_->setMaximumHeight(240);
    statusPanel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    statusPanel_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    statusPanel_->setVisible(false);
    statusPanel_->setPlaceholderText(QStringLiteral("诊断信息"));

    QWidget *control = new QWidget(workspaceSplitter_);
    control->setObjectName(QStringLiteral("workspaceControlPane"));
    QScrollArea *controlScroll = new QScrollArea(control);
    controlScroll->setObjectName(QStringLiteral("workspaceControlScroll"));
    controlScroll->setWidgetResizable(true);
    controlScroll->setFrameShape(QFrame::NoFrame);
    controlScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    controlScroll->viewport()->setObjectName(QStringLiteral("workspaceControlViewport"));
    QWidget *controlContent = new QWidget;
    controlContent->setObjectName(QStringLiteral("workspaceControlContent"));
    controlScroll->setWidget(controlContent);
    QVBoxLayout *controlOuter = new QVBoxLayout(control);
    controlOuter->setContentsMargins(0, 0, 0, 0);
    controlOuter->setSpacing(0);
    controlOuter->addWidget(controlScroll, 1);
    QVBoxLayout *controlLayout = new QVBoxLayout(controlContent);
    controlLayout->setContentsMargins(18, 18, 18, 16);
    controlLayout->setSpacing(12);
    auto *assistant = new QHBoxLayout;
    auto *spark = new QLabel(controlContent);
    spark->setPixmap(symbol(Glyph::Spark, QColor("#08756D"), 22));
    assistant->addWidget(spark);
    auto *title = new QLabel(QStringLiteral("AI 编排助手"), controlContent);
    title->setObjectName(QStringLiteral("assistantTitle"));
    assistant->addWidget(title, 1);
    controlLayout->addLayout(assistant);

    auto *composer = new QFrame(controlContent);
    composer->setObjectName(QStringLiteral("composer"));
    auto *inputLayout = new QVBoxLayout(composer);
    inputLayout->setContentsMargins(9, 8, 9, 9);
    inputLayout->setSpacing(16);
    inputLayout->addWidget(promptInput_);
    connect(qApp, &QApplication::focusChanged, composer, [this, composer](QWidget *old, QWidget *now) {
        if (old != promptInput_ && now != promptInput_) return;
        composer->setProperty("editing", now == promptInput_);
        composer->style()->unpolish(composer);
        composer->style()->polish(composer);
        composer->update();
    });
    auto *submit = new QHBoxLayout;
    progressLabel_->setWordWrap(true);
    submit->addWidget(progressLabel_, 1);
    composeButton_->setIcon(QIcon(symbol(Glyph::Send, Qt::white)));
    submit->addWidget(cancelComposeButton_);
    submit->addWidget(composeButton_);
    inputLayout->addLayout(submit);
    controlLayout->addWidget(composer);
    personalSlot_ = new QVBoxLayout;
    controlLayout->addLayout(personalSlot_);

    auto section = [controlContent, controlLayout](const QString &name) {
        auto *heading = new QLabel(name, controlContent);
        heading->setObjectName(QStringLiteral("sectionTitle"));
        controlLayout->addWidget(heading);
    };
    section(QStringLiteral("布局工具"));
    layoutEditButton_ = new QPushButton(QStringLiteral("布局编辑"), controlContent);
    layoutEditButton_->setObjectName(QStringLiteral("layoutEditButton"));
    layoutEditButton_->setCheckable(true);
    layoutEditButton_->setToolTip(QStringLiteral("开启后显示组件拖拽把手与落点预览"));
    marketToggle_ = new QPushButton(QStringLiteral("组件市场"), controlContent);
    marketToggle_->setObjectName(QStringLiteral("marketToggleButton"));
    marketToggle_->setCheckable(true);
    marketToggle_->setToolTip(QStringLiteral("浏览、搜索并添加已启用组件和可信预设"));
    layoutEditButton_->setIcon(QIcon(symbol(Glyph::Edit)));
    marketToggle_->setIcon(QIcon(symbol(Glyph::Grid)));
    auto *workspaceTools = new QHBoxLayout;
    workspaceTools->setSpacing(8);
    workspaceTools->addWidget(layoutEditButton_);
    workspaceTools->addWidget(marketToggle_);
    controlLayout->addLayout(workspaceTools);
    marketPanel_ = new ComponentMarketPanel(catalog_, validator_, controlContent);
    marketPanel_->setObjectName(QStringLiteral("componentMarketPanel"));
    marketPanel_->setMinimumHeight(310);
    marketPanel_->setMaximumHeight(560);
    marketPanel_->setVisible(false);
    controlLayout->addWidget(marketPanel_, 1);

    section(QStringLiteral("布局文件"));
    importButton_->setIcon(QIcon(symbol(Glyph::Import)));
    exportButton_->setIcon(QIcon(symbol(Glyph::Export)));
    restoreDefaultButton_->setIcon(QIcon(symbol(Glyph::Reset)));
    auto *documentActions = new QHBoxLayout;
    documentActions->setSpacing(8);
    documentActions->addWidget(importButton_);
    documentActions->addWidget(exportButton_);
    controlLayout->addLayout(documentActions);
    controlLayout->addWidget(restoreDefaultButton_);
    controlLayout->addStretch();

    auto *footer = new QFrame(control);
    footer->setObjectName(QStringLiteral("diagnosticFooter"));
    auto *log = new QVBoxLayout(footer);
    log->setContentsMargins(16, 10, 16, 16);
    log->setSpacing(6);
    diagnosticsToggle_->setIcon(QIcon(symbol(Glyph::Pulse)));
    log->addWidget(diagnosticsToggle_);
    log->addWidget(statusSummary_);
    log->addWidget(statusPanel_);
    footer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    controlOuter->addWidget(footer);

    QWidget *stage = new QWidget(workspaceSplitter_);
    stage->setObjectName(QStringLiteral("surfaceStage"));
    QVBoxLayout *stageLayout = new QVBoxLayout(stage);
    stageLayout->setContentsMargins(16, 12, 12, 0);
    stageLayout->setSpacing(12);
    auto *bar = new QHBoxLayout;
    auto *stageTitle = new QLabel(QStringLiteral("当前布局"), stage);
    stageTitle->setObjectName(QStringLiteral("stageTitle"));
    bar->addWidget(stageTitle);
    surfaceMetadata_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    surfaceMetadata_->setWordWrap(true);
    bar->addWidget(surfaceMetadata_, 1);
    stageLayout->addLayout(bar);
    stageLayout->addWidget(surfaceScrollArea_, 1);

    control->setMinimumWidth(284);
    workspaceSplitter_->setChildrenCollapsible(false);
    stage->setMinimumWidth(360);
    workspaceSplitter_->addWidget(control);
    workspaceSplitter_->addWidget(stage);
    workspaceSplitter_->setStretchFactor(0, 0);
    workspaceSplitter_->setStretchFactor(1, 1);
    workspaceSplitter_->setSizes(QList<int>() << 304 << 596);
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(workspaceSplitter_);

    renderer_ = new SurfaceRenderer(surfaceHost_, &registry, validator);
    workspace_ = new WorkspaceController(renderer_);
    surfaceHost_->layout()->setSizeConstraint(QLayout::SetMinAndMaxSize);
    const CompositionClientConfig config = CompositionClientConfig::fromApplication();
    compositionClient_ = new CompositionClient(config, *workspace_, this);
    surfaceDocumentClient_ = new SurfaceDocumentClient(config, this);
    compileClient_ = new SurfaceCompileClient(config, this);

    connect(compileClient_, &SurfaceCompileClient::candidateReady, this,
            [this](const QByteArray &surface, quint64 identity, quint64 revision) {
        const QString source = pendingCompileSource_.isEmpty()
            ? QStringLiteral("手动编辑") : pendingCompileSource_;
        const QString success = pendingCompileSuccess_.isEmpty()
            ? QStringLiteral("布局已更新") : pendingCompileSuccess_;
        pendingCompileSource_.clear();
        pendingCompileSuccess_.clear();
        const SurfaceApplyResult result = workspace_->submit(surface, source, {identity, revision});
        if (result.applied) {
            marketStatusMessage_.clear();
            setDocumentButtonsEnabled(true);
            updateSurfaceMetadata(workspace_->currentSurface(), source, QStringLiteral("已应用"));
            setConsoleState(QStringLiteral("success"), success);
            appendDiagnostic(QStringLiteral("布局操作已通过校验并应用。"), QString(), QString(), true, source);
            onSurfaceChanged();
        } else {
            const QString message = result.diagnostics.join(QStringLiteral("; "));
            const QString code = message.contains(QStringLiteral("过期"))
                ? QStringLiteral("stale_layout") : QStringLiteral("invalid_surface");
            marketStatusMessage_ = chineseDiagnostic(code, message);
            setConsoleState(QStringLiteral("error"), QStringLiteral("布局操作失败"));
            appendDiagnostic(chineseDiagnostic(code, message), code, message);
            setDocumentButtonsEnabled(true);
        }
    });
    connect(compileClient_, &SurfaceCompileClient::compileFailed, this,
            [this](const QString &code, const QString &message) {
        pendingCompileSource_.clear();
        pendingCompileSuccess_.clear();
        marketStatusMessage_ = chineseDiagnostic(code, message);
        setConsoleState(QStringLiteral("error"), QStringLiteral("布局操作失败"));
        appendDiagnostic(chineseDiagnostic(code, message), code, message);
        setDocumentButtonsEnabled(true);
    });

    setupLayoutEditing();
    connect(diagnosticsToggle_, &QPushButton::toggled, this, [this](bool expanded) {
        statusPanel_->setVisible(expanded);
        statusSummary_->setVisible(!expanded);
        updateDiagnosticTitle();
        if (expanded) statusPanel_->verticalScrollBar()->setValue(0);
    });
    connect(composeButton_, &QPushButton::clicked, this, [this]() {
        if (isBusy()) return;
        if (compositionGate_) compositionGate_(promptInput_->text());
        else composePrompt(promptInput_->text());
    });
    connect(cancelComposeButton_, &QPushButton::clicked, this, &HostShell::cancelComposition);
    connect(compositionClient_, &CompositionClient::compositionCandidate, this,
            [this](const QByteArray &surface, const QString &notice, quint64 identity, quint64 revision) {
        QElapsedTimer timer;
        timer.start();
        const SurfaceApplyResult result = workspace_->submit(surface, QStringLiteral("模型"),
                                                              {identity, revision});
        const qint64 elapsed = timer.elapsed();
        // A successful candidate and its optional notice describe the same operation.
        if (result.applied) {
            QString summary = QStringLiteral("编排目标已校验并应用。");
            if (notice == QStringLiteral("ambiguous_layout_fallback"))
                summary = QStringLiteral("需求尚不明确，已使用当前合法布局；请补充具体组件及方向。");
            else if (!notice.isEmpty())
                summary = QStringLiteral("已应用可用布局；如需精确调整，可补充组件名称、位置或比例。");
            appendDiagnostic(summary, notice, QString(), true, QStringLiteral("AI 编排"));
        }
        compositionClient_->reportCandidateResult(surface, notice, result, elapsed);
    });
    connect(compositionClient_, &CompositionClient::compositionApplied,
            this, [this](const QByteArray &surfaceJson) {

        marketStatusMessage_.clear();
        updateSurfaceMetadata(surfaceJson, QStringLiteral("模型"), QStringLiteral("已应用"));
        setConsoleState(QStringLiteral("success"), QStringLiteral("编排成功"));
        setDocumentButtonsEnabled(true);
        onSurfaceChanged();
        emit compositionCommitted(pendingPrompt_);
    });
    connect(compositionClient_, &CompositionClient::compositionFailed,
            this, [this](const QString &code, const QString &message) {
        setDocumentButtonsEnabled(true);
        if (code == QStringLiteral("stale_layout")) {
            appendDiagnostic(chineseDiagnostic(code, message), code, message, false);
            return;
        }
        setConsoleState(QStringLiteral("error"), QStringLiteral("编排失败"));
        appendDiagnostic(chineseDiagnostic(code, message), code, message, true, QStringLiteral("AI 编排"));
    });
    connect(compositionClient_, &CompositionClient::compositionCancelled,
            this, [this]() {
        pendingPrompt_.clear();
        setDocumentButtonsEnabled(true);
        setConsoleState(QStringLiteral("cancelled"), QStringLiteral("已终止编排"));
        appendDiagnostic(QStringLiteral("用户已终止本次 AI 编排，未应用任何候选布局。"),
                         QStringLiteral("composition_cancelled"), QString(), true,
                         QStringLiteral("AI 编排"));
    });
    connect(surfaceDocumentClient_, &SurfaceDocumentClient::candidateReady, this,
            [this](const QString &operation, const QByteArray &surfaceJson, quint64 identity, quint64 revision) {
        const bool importing = operation == QStringLiteral("import");
        const QString source = pendingDocumentSource_.isEmpty()
            ? (importing ? QStringLiteral("导入") : QStringLiteral("默认")) : pendingDocumentSource_;
        const QString success = pendingDocumentSuccess_.isEmpty()
            ? (importing ? QStringLiteral("导入成功") : QStringLiteral("已恢复默认")) : pendingDocumentSuccess_;
        pendingDocumentSource_.clear();
        pendingDocumentSuccess_.clear();
        if (workspace_->isCurrent({identity, revision})) {
            applySurfaceWithSource(surfaceJson, source, success);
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
        const QString pendingSource = pendingDocumentSource_;
        pendingDocumentSource_.clear();
        pendingDocumentSuccess_.clear();
        if (pendingSource == QStringLiteral("预设")) {
            marketStatusMessage_ = chineseDiagnostic(code, message);
        }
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
    connect(layoutEditButton_, &QPushButton::toggled, this, [this](bool enabled) {
        setLayoutEditing(enabled);
    });
    connect(marketToggle_, &QPushButton::toggled, this, [this, controlScroll](bool expanded) {
        marketPanel_->setVisible(expanded);
        if (expanded) {
            QTimer::singleShot(0, this, [this, controlScroll]() {
                if (marketPanel_->isVisible()) controlScroll->ensureWidgetVisible(marketPanel_, 0, 8);
            });
        }
    });
    connect(marketPanel_, &ComponentMarketPanel::addRequested, this,
            [this](const QString &type) { addComponent(type); });
    connect(marketPanel_, &ComponentMarketPanel::presetApplyRequested, this,
            [this](const QString &presetId) { applyPreset(presetId); });
    connect(marketPanel_, &ComponentMarketPanel::dragRequested, this,
            [this](const QString &type, QWidget *sourceWidget) {
        ComponentDragSource source;
        source.kind = ComponentDragSource::NewComponent;
        source.type = type;
        startComponentDrag(source, sourceWidget);
    });
    setTabOrder(promptInput_, composeButton_);
    setTabOrder(composeButton_, cancelComposeButton_);
    setTabOrder(cancelComposeButton_, layoutEditButton_);
    setTabOrder(layoutEditButton_, marketToggle_);
    setTabOrder(marketToggle_, importButton_);
    setTabOrder(importButton_, exportButton_);
    setTabOrder(exportButton_, restoreDefaultButton_);
    setTabOrder(restoreDefaultButton_, diagnosticsToggle_);
    syncOperationControls();
}

HostShell::~HostShell()
{
    delete compositionClient_;
    delete surfaceDocumentClient_;
    delete compileClient_;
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
        marketStatusMessage_.clear();
        updateSurfaceMetadata(workspace_->currentSurface(), source, QStringLiteral("已应用"));
        setConsoleState(QStringLiteral("success"), successText);
        appendDiagnostic(QStringLiteral("界面已成功应用。"), QString(), QString(), true, source);
        onSurfaceChanged();
    } else {
        setConsoleState(QStringLiteral("error"), QStringLiteral("界面无效"));
        appendDiagnostic(QStringLiteral("界面校验失败，已保留最后有效界面。"),
                         QStringLiteral("invalid_surface"),
                         result.diagnostics.join(QStringLiteral("\n")));
    }
    return result;
}

void HostShell::setExternalBusy(bool busy)
{
    externalBusy_ = busy;
    if (busy) setLayoutEditing(false);
    syncOperationControls();
    setLayoutHandlesEnabled(!isBusy());
    emit operationChanged();
}

void HostShell::setPersonalPanel(QWidget *panel)
{
    personalSlot_->addWidget(panel);
}

void HostShell::composePrompt(const QString &prompt)
{
    if (isBusy()) return;
    if (workspace_->currentSurface().isEmpty()) {
        setConsoleState(QStringLiteral("error"), QStringLiteral("无法请求"));
        appendDiagnostic(QStringLiteral("请先应用一个初始界面。"),
                 QStringLiteral("missing_initial_surface"),
                 QStringLiteral("Current Surface is empty"));
        return;
    }
    setLayoutEditing(false);
    marketStatusMessage_.clear();
    setConsoleState(QStringLiteral("busy"), QStringLiteral("请求中…"));
    setDocumentButtonsEnabled(false);
    pendingPrompt_ = prompt;
    if (!compositionClient_->compose(prompt, workspace_->currentSurface())) {
        setDocumentButtonsEnabled(true);
    } else {
        syncOperationControls();
    }
}

void HostShell::cancelComposition()
{
    if (compositionClient_) compositionClient_->cancel();
}

bool HostShell::applyHistory(const QByteArray &surface)
{
    return requestDocumentImport(surface, QStringLiteral("历史布局"),
                                 QStringLiteral("历史布局已应用"), QStringLiteral("正在校验历史布局…"));
}

bool HostShell::applyFavorite(const QByteArray &surface)
{
    return requestDocumentImport(surface, QStringLiteral("收藏"),
                                 QStringLiteral("收藏布局已应用"), QStringLiteral("正在校验收藏布局…"));
}

SurfaceApplyResult HostShell::restoreSessionSurface(const QByteArray &surface)
{
    return applySurfaceWithSource(surface, QStringLiteral("会话恢复"), QStringLiteral("会话已恢复"));
}

bool HostShell::importSurfaceDocument(const QByteArray &document)
{
    if (isBusy() || !importButton_->isEnabled()) return false;
    return requestDocumentImport(document, QStringLiteral("导入"),
                                 QStringLiteral("导入成功"), QStringLiteral("正在校验导入…"));
}

bool HostShell::requestDocumentImport(const QByteArray &document, const QString &source,
                                      const QString &successText, const QString &busyText)
{
    if (isBusy()) return false;
    setLayoutEditing(false);
    pendingDocumentSource_ = source;
    pendingDocumentSuccess_ = successText;
    documentRevision_ = workspace_->revision();
    setConsoleState(QStringLiteral("busy"), busyText);
    setDocumentButtonsEnabled(false);
    const bool started = surfaceDocumentClient_->importDocument(document, workspace_->beginRequest());
    if (!started) {
        pendingDocumentSource_.clear();
        pendingDocumentSuccess_.clear();
        if (isBusy()) {
            setDocumentButtonsEnabled(true);
        }
    }
    return started;
}

bool HostShell::exportCurrentSurface(const QString &targetPath)
{
    if (isBusy() || !exportButton_->isEnabled() || targetPath.isEmpty() || workspace_->currentSurface().isEmpty()) {
        return false;
    }
    setLayoutEditing(false);
    pendingExportPath_ = targetPath;
    documentRevision_ = workspace_->revision();
    setConsoleState(QStringLiteral("busy"), QStringLiteral("正在复核导出…"));
    setDocumentButtonsEnabled(false);
    return surfaceDocumentClient_->exportDocument(workspace_->currentSurface());
}

bool HostShell::restoreDefaultSurface()
{
    if (isBusy()) return false;
    setLayoutEditing(false);
    const QByteArray document = defaultSurfaceResource();
    if (document.isEmpty()) {
        appendDiagnostic(QStringLiteral("默认排版资源不可用，当前界面保持不变。"),
                         QStringLiteral("default_surface_unavailable"), QString());
        return false;
    }
    marketStatusMessage_.clear();
    return applySurfaceWithSource(document, QStringLiteral("默认"),
                                  QStringLiteral("已恢复默认")).applied;
}

bool HostShell::addComponent(const QString &componentType)
{
    if (isBusy()) return false;
    if (!catalog_.multiplicity.contains(componentType)) {
        marketStatusMessage_ = QStringLiteral("该组件未启用或未注册。");
        syncOperationControls();
        return false;
    }
    const QByteArray surface = workspace_->currentSurface();
    if (surface.isEmpty()) {
        marketStatusMessage_ = QStringLiteral("尚无有效布局，请先应用默认排版或导入文档。");
        syncOperationControls();
        return false;
    }
    if (!catalog_.multiplicity.value(componentType) && typeCount(componentType) > 0) {
        marketStatusMessage_ = QStringLiteral("该组件为单实例，请先移除已有组件后再添加。");
        appendDiagnostic(QStringLiteral("单实例组件已存在，未提交重复添加。"),
                         QStringLiteral("duplicate_single_instance"), componentType);
        syncOperationControls();
        return false;
    }
    QStringList diagnostics;
    const QJsonObject plan = LayoutPlanBuilder::clickAddPlan(surface, componentType, &diagnostics);
    if (plan.isEmpty()) {
        marketStatusMessage_ = diagnostics.isEmpty()
            ? QStringLiteral("无法生成添加目标。") : diagnostics.join(QStringLiteral("；"));
        appendDiagnostic(QStringLiteral("组件添加目标无法生成，当前页面保持不变。"),
                         QStringLiteral("invalid_layout_plan"), diagnostics.join(QStringLiteral("\n")));
        syncOperationControls();
        return false;
    }
    setLayoutEditing(false);
    marketStatusMessage_.clear();
    return startCompileRequest(surface, workspace_->revision(), plan,
                               QStringLiteral("组件添加"), QStringLiteral("组件已添加"));
}

bool HostShell::applyPreset(const QString &presetId)
{
    if (isBusy()) return false;
    if (!marketPanel_ || !marketPanel_->presetIds().contains(presetId)
            || !marketPanel_->presetAvailable(presetId)) {
        marketStatusMessage_ = QStringLiteral("该布局预设当前不可用，或引用了未启用组件。");
        appendDiagnostic(QStringLiteral("布局预设不可用，当前页面保持不变。"),
                         QStringLiteral("preset_unavailable"), presetId);
        syncOperationControls();
        return false;
    }
    static const QRegularExpression idPattern(QStringLiteral("\\A[a-z][a-z0-9_]*\\z"));
    if (!idPattern.match(presetId).hasMatch()) return false;
    QFile file(QStringLiteral(":/a2ui/presets/%1.json").arg(presetId));
    if (!file.open(QIODevice::ReadOnly)) {
        marketStatusMessage_ = QStringLiteral("预设资源无法读取。");
        syncOperationControls();
        return false;
    }
    const QByteArray document = file.readAll();
    const SurfaceValidationResult validation = validator_.validate(document);
    if (!validation.isValid) {
        marketStatusMessage_ = validation.diagnostics.isEmpty()
            ? QStringLiteral("预设未通过校验。") : validation.diagnostics.first();
        appendDiagnostic(QStringLiteral("布局预设未通过校验，当前页面保持不变。"),
                         QStringLiteral("invalid_surface_document"),
                         validation.diagnostics.join(QStringLiteral("\n")));
        syncOperationControls();
        return false;
    }
    marketStatusMessage_.clear();
    return requestDocumentImport(document, QStringLiteral("预设"),
                                 QStringLiteral("预设已应用"), QStringLiteral("正在校验预设…"));
}

bool HostShell::removeComponent(const QString &componentId)
{
    if (isBusy()) return false;
    const QByteArray surface = workspace_->currentSurface();
    if (surface.isEmpty()) return false;
    QStringList diagnostics;
    const QJsonObject plan = LayoutPlanBuilder::removeLeafPlan(surface, componentId, &diagnostics);
    if (plan.isEmpty()) {
        marketStatusMessage_ = diagnostics.isEmpty()
            ? QStringLiteral("无法定位要删除的组件。") : diagnostics.join(QStringLiteral("；"));
        appendDiagnostic(QStringLiteral("组件无法移除，当前页面保持不变。"),
                         QStringLiteral("invalid_layout_plan"), diagnostics.join(QStringLiteral("\n")));
        syncOperationControls();
        return false;
    }
    marketStatusMessage_.clear();
    return startCompileRequest(surface, workspace_->revision(), plan,
                               QStringLiteral("手动编辑"), QStringLiteral("组件已移除"));
}

bool HostShell::applyManualDrop(const ComponentDragSource &source, const LayoutDropTarget &target)
{
    if (isBusy()) return false;
    const QByteArray surface = workspace_->currentSurface();
    return applyManualDropFromSurface(surface, workspace_->revision(), source, target);
}

bool HostShell::applyManualDropFromSurface(const QByteArray &surface, quint64 baselineRevision,
                                           const ComponentDragSource &source,
                                           const LayoutDropTarget &target)
{
    if (isBusy()) return false;
    if (surface.isEmpty()) {
        marketStatusMessage_ = QStringLiteral("尚无有效布局，无法执行手动编辑。");
        syncOperationControls();
        return false;
    }
    if (workspace_->revision() != baselineRevision) {
        marketStatusMessage_ = QStringLiteral("布局版本已变化，本次手动编辑已过期。");
        appendDiagnostic(QStringLiteral("布局请求已过期，当前有效页面已保留。"),
                         QStringLiteral("stale_layout"), QStringLiteral("surface revision changed"));
        syncOperationControls();
        return false;
    }
    QStringList diagnostics;
    const QJsonObject plan = LayoutPlanBuilder::manualEditPlan(surface, source, target, &diagnostics);
    if (plan.isEmpty()) {
        marketStatusMessage_ = diagnostics.isEmpty()
            ? QStringLiteral("手动编辑目标无效。") : diagnostics.join(QStringLiteral("；"));
        appendDiagnostic(QStringLiteral("手动编辑目标未通过本地校验，当前页面保持不变。"),
                         QStringLiteral("invalid_layout_plan"), diagnostics.join(QStringLiteral("\n")));
        syncOperationControls();
        return false;
    }
    const QJsonObject currentPlan = LayoutPlanBuilder::planFromSurface(surface, 0);
    if (LayoutPlanBuilder::plansEqual(currentPlan, plan)) {
        marketStatusMessage_ = QStringLiteral("布局未发生变化。");
        appendDiagnostic(QStringLiteral("落点与当前布局相同，未提交变更。"), QString(), QString());
        syncOperationControls();
        return false;
    }
    marketStatusMessage_.clear();
    return startCompileRequest(surface, baselineRevision, plan,
                               QStringLiteral("手动编辑"), QStringLiteral("手动编辑已应用"));
}

bool HostShell::startCompileRequest(const QByteArray &surface, quint64 baselineRevision,
                                    const QJsonObject &plan, const QString &source,
                                    const QString &successText)
{
    if (isBusy()) return false;
    if (workspace_->revision() != baselineRevision) {
        marketStatusMessage_ = QStringLiteral("布局版本已变化，本次操作已过期。");
        appendDiagnostic(QStringLiteral("布局请求已过期，当前有效页面已保留。"),
                         QStringLiteral("stale_layout"), QStringLiteral("surface revision changed"));
        syncOperationControls();
        return false;
    }
    const WorkspaceController::Request token = workspace_->beginRequest();
    if (token.revision != baselineRevision) {
        marketStatusMessage_ = QStringLiteral("布局版本已变化，本次操作已过期。");
        appendDiagnostic(QStringLiteral("布局请求已过期，当前有效页面已保留。"),
                         QStringLiteral("stale_layout"), QStringLiteral("surface revision changed"));
        syncOperationControls();
        return false;
    }
    pendingCompileSource_ = source;
    pendingCompileSuccess_ = successText;
    marketStatusMessage_.clear();
    setDocumentButtonsEnabled(false);
    const bool started = compileClient_->compile(surface, plan, token);
    if (!started && operationPending_) {
        setDocumentButtonsEnabled(true);
    }
    return started;
}

void HostShell::setupLayoutEditing()
{
    layoutDecorationTimer_ = new QTimer(this);
    layoutDecorationTimer_->setInterval(200);
    connect(layoutDecorationTimer_, &QTimer::timeout, this,
            [this]() { positionLayoutDecorations(); });
}

void HostShell::setLayoutEditing(bool enabled)
{
    if (layoutEditing_ == enabled) return;
    if (enabled && (isBusy() || !workspace_
                    || workspace_->currentSurface().isEmpty())) {
        if (layoutEditButton_) {
            const QSignalBlocker blocker(layoutEditButton_);
            layoutEditButton_->setChecked(false);
        }
        return;
    }
    layoutEditing_ = enabled;
    if (layoutEditButton_ && layoutEditButton_->isChecked() != enabled) {
        const QSignalBlocker blocker(layoutEditButton_);
        layoutEditButton_->setChecked(enabled);
    }
    if (layoutDecorationTimer_) {
        if (enabled) layoutDecorationTimer_->start();
        else layoutDecorationTimer_->stop();
    }
    if (enabled) {
        if (!dropOverlay_) {
            dropOverlay_ = new LayoutDropOverlay(surfaceHost_);
            dropOverlay_->setDropHandler(
                [this](const ComponentDragSource &source, const LayoutDropTarget &target) {
                applyManualDropFromSurface(dragBaselineSurface_, dragBaselineRevision_,
                                           source, target);
            });
        }
        refreshLayoutDecorations();
    } else {
        clearLayoutDecorations();
        if (dropOverlay_) {
            delete dropOverlay_;
            dropOverlay_ = 0;
        }
    }
    if (marketPanel_) {
        marketPanel_->setState(workspace_->currentSurface(), isBusy(),
                               layoutEditing_, marketStatusMessage_);
    }
}

bool HostShell::isLayoutEditing() const
{
    return layoutEditing_;
}

void HostShell::refreshLayoutDecorations()
{
    clearLayoutDecorations();
    if (!layoutEditing_ || !workspace_ || workspace_->currentSurface().isEmpty()) {
        return;
    }
    const QJsonDocument document = QJsonDocument::fromJson(workspace_->currentSurface());
    const QJsonArray nodes = document.object().value(QStringLiteral("nodes")).toArray();
    for (const QJsonValue &value : nodes) {
        const QJsonObject node = value.toObject();
        const QString id = node.value(QStringLiteral("id")).toString();
        const QString type = node.value(QStringLiteral("type")).toString();
        if (id.isEmpty() || type.isEmpty() || type == QStringLiteral("Row")
                || type == QStringLiteral("Column") || !renderer_->nodeWidget(id)) {
            continue;
        }
        QWidget *card = renderer_->nodeWidget(id);
        QWidget *handle = new QWidget(surfaceHost_);
        handle->setObjectName(QStringLiteral("layoutEditHandle"));
        handle->setAttribute(Qt::WA_StyledBackground, true);
        handle->setProperty("componentId", id);
        handle->setProperty("componentType", type);
        QHBoxLayout *layout = new QHBoxLayout(handle);
        layout->setContentsMargins(4, 3, 4, 3);
        layout->setSpacing(3);
        QPushButton *dragButton = new QPushButton(QStringLiteral("拖动"), handle);
        dragButton->setObjectName(QStringLiteral("layoutDragHandle"));
        dragButton->setProperty("componentId", id);
        dragButton->setFocusPolicy(Qt::StrongFocus);
        dragButton->setIcon(QIcon(symbol(Glyph::Move, QColor("#08756D"), 14)));
        dragButton->setIconSize(QSize(14, 14));
        dragButton->setAccessibleName(QStringLiteral("拖动组件"));
        dragButton->setToolTip(QStringLiteral("拖动以移动或包裹该组件"));
        QPushButton *deleteButton = new QPushButton(QStringLiteral("移除"), handle);
        deleteButton->setObjectName(QStringLiteral("layoutDeleteHandle"));
        deleteButton->setProperty("componentId", id);
        deleteButton->setFocusPolicy(Qt::StrongFocus);
        deleteButton->setIcon(QIcon(symbol(Glyph::Remove, QColor("#A33141"), 14)));
        deleteButton->setIconSize(QSize(14, 14));
        deleteButton->setAccessibleName(QStringLiteral("移除组件"));
        deleteButton->setToolTip(QStringLiteral("从当前布局移除该组件"));
        layout->addWidget(dragButton);
        layout->addWidget(deleteButton);
        handle->adjustSize();
        if (QLayout *header = cardHeader(card)) {
            header->setContentsMargins(0, 0, handle->width() + 8, 0);
        }
        layoutHandles_.insert(id, handle);
        connect(dragButton, &QPushButton::pressed, this, [this, type, id, dragButton]() {
            if (isBusy() || !layoutEditing_) return;
            // Keyboard activation only focuses the handle; dragging is pointer-driven.
            if (!(QApplication::mouseButtons() & Qt::LeftButton)) return;
            ComponentDragSource source;
            source.kind = ComponentDragSource::ExistingComponent;
            source.type = type;
            source.id = id;
            startComponentDrag(source, dragButton);
        });
        connect(deleteButton, &QPushButton::clicked, this, [this, id]() {
            removeComponent(id);
        });
    }
    positionLayoutDecorations();
}

void HostShell::positionLayoutDecorations()
{
    if (!layoutEditing_ || !surfaceHost_) return;
    const bool enabled = !isBusy();
    for (auto it = layoutHandles_.begin(); it != layoutHandles_.end(); ++it) {
        QWidget *handle = it.value();
        QWidget *leaf = renderer_ ? renderer_->nodeWidget(it.key()) : 0;
        if (!leaf) {
            handle->hide();
            continue;
        }
        const QPoint origin = leaf->mapTo(surfaceHost_, QPoint(0, 0));
        handle->move(origin + QPoint(qMax(4, leaf->width() - handle->width() - 8), 8));
        handle->setEnabled(enabled);
        handle->setVisible(enabled);
        handle->raise();
    }
    if (dropOverlay_) {
        dropOverlay_->setGeometry(surfaceHost_->rect());
        if (dropOverlay_->isVisible()) {
            dropOverlay_->raise();
        }
    }
}

void HostShell::clearLayoutDecorations()
{
    if (dropOverlay_) {
        dropOverlay_->endDrag();
    }
    for (auto it = layoutHandles_.begin(); it != layoutHandles_.end(); ++it) {
        QWidget *card = renderer_ ? renderer_->nodeWidget(it.key()) : 0;
        if (QLayout *header = cardHeader(card)) header->setContentsMargins(0, 0, 0, 0);
        delete it.value();
    }
    layoutHandles_.clear();
}

void HostShell::setLayoutHandlesEnabled(bool enabled)
{
    for (auto it = layoutHandles_.begin(); it != layoutHandles_.end(); ++it) {
        it.value()->setEnabled(enabled);
        it.value()->setVisible(enabled && layoutEditing_);
    }
}

bool HostShell::startComponentDrag(const ComponentDragSource &source, QWidget *sourceWidget)
{
    if (isBusy() || !layoutEditing_ || !workspace_
            || workspace_->currentSurface().isEmpty()) {
        return false;
    }
    if (source.kind == ComponentDragSource::NewComponent
            && !catalog_.multiplicity.contains(source.type)) {
        return false;
    }
    if (source.kind == ComponentDragSource::ExistingComponent
            && (source.id.isEmpty() || !renderer_->nodeWidget(source.id))) {
        return false;
    }
    dragBaselineSurface_ = workspace_->currentSurface();
    dragBaselineRevision_ = workspace_->revision();
    if (dropOverlay_) {
        dropOverlay_->setGeometry(surfaceHost_->rect());
        dropOverlay_->beginDrag(dragBaselineSurface_, currentNodeRects(), source);
        dropOverlay_->raise();
    }
    QDrag drag(sourceWidget ? sourceWidget : this);
    QMimeData *mime = new QMimeData;
    mime->setData(ComponentDragSource::mimeType(), source.encode());
    drag.setMimeData(mime);
    componentDragActive_ = true;
    emit operationChanged();
    drag.exec(Qt::MoveAction);
    componentDragActive_ = false;
    if (dropOverlay_) {
        dropOverlay_->endDrag();
    }
    syncOperationControls();
    emit operationChanged();
    return true;
}

bool HostShell::resolveLayoutDrop(const QPointF &positionInSurfaceHost,
                                  const ComponentDragSource &source,
                                  LayoutDropTarget *target, QString *diagnostic) const
{
    if (!target || !workspace_ || workspace_->currentSurface().isEmpty()) {
        if (diagnostic) *diagnostic = QStringLiteral("当前没有可用的布局");
        return false;
    }
    return LayoutDropResolver::resolve(workspace_->currentSurface(), currentNodeRects(),
                                       positionInSurfaceHost, source, target, diagnostic);
}

QMap<QString, QRectF> HostShell::currentNodeRects() const
{
    QMap<QString, QRectF> rects;
    if (!renderer_ || !surfaceHost_) return rects;
    const QMap<QString, QWidget *> widgets = renderer_->nodeWidgets();
    for (auto it = widgets.constBegin(); it != widgets.constEnd(); ++it) {
        QWidget *widget = it.value();
        if (!widget) continue;
        const QPoint origin = widget->mapTo(surfaceHost_, QPoint(0, 0));
        rects.insert(it.key(), QRectF(QPointF(origin), QSizeF(widget->width(), widget->height())));
    }
    return rects;
}

int HostShell::typeCount(const QString &type) const
{
    int count = 0;
    const QJsonArray nodes = QJsonDocument::fromJson(workspace_->currentSurface())
        .object().value(QStringLiteral("nodes")).toArray();
    for (const QJsonValue &value : nodes) {
        if (value.toObject().value(QStringLiteral("type")).toString() == type) {
            ++count;
        }
    }
    return count;
}

QPushButton *HostShell::marketToggleButton() const { return marketToggle_; }
QPushButton *HostShell::layoutEditButton() const { return layoutEditButton_; }
ComponentMarketPanel *HostShell::componentMarketPanel() const { return marketPanel_; }

void HostShell::updateSurfaceMetadata(const QByteArray &surfaceJson,
                                      const QString &source, const QString &state)
{
    const QJsonObject document = QJsonDocument::fromJson(surfaceJson).object();
    surfaceMetadata_->setText(QStringLiteral("%1  /  %2 个节点  /  来源：%3  /  %4  v%5")
        .arg(document.value(QStringLiteral("surfaceId")).toString())
        .arg(document.value(QStringLiteral("nodes")).toArray().size())
        .arg(source, state).arg(workspace_->revision()));
}

void HostShell::setDocumentButtonsEnabled(bool enabled)
{
    operationPending_ = !enabled;
    syncOperationControls();
    setLayoutHandlesEnabled(!isBusy());
    emit operationChanged();
}

void HostShell::syncOperationControls()
{
    if (!workspace_) return;
    const bool enabled = !isBusy();
    const bool composing = compositionClient_ && compositionClient_->isComposing();
    cancelComposeButton_->setVisible(composing);
    cancelComposeButton_->setEnabled(composing);
    composeButton_->setEnabled(enabled);
    importButton_->setEnabled(enabled);
    restoreDefaultButton_->setEnabled(enabled);
    exportButton_->setEnabled(enabled && !workspace_->currentSurface().isEmpty());
    if (layoutEditButton_) {
        layoutEditButton_->setEnabled(enabled && !workspace_->currentSurface().isEmpty());
    }
    if (marketPanel_ && !componentDragActive_) {
        marketPanel_->setState(workspace_->currentSurface(), isBusy(),
                               layoutEditing_, marketStatusMessage_);
    }
}

void HostShell::onSurfaceChanged()
{
    syncOperationControls();
    refreshLayoutDecorations();
    emit layoutChanged();
}

QLineEdit *HostShell::promptInput() const { return promptInput_; }
QPushButton *HostShell::composeButton() const { return composeButton_; }
QPushButton *HostShell::cancelComposeButton() const { return cancelComposeButton_; }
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

void HostShell::updateDiagnosticTitle()
{
    diagnosticsToggle_->setText(QStringLiteral("诊断信息   %1   ·   %2")
        .arg(statusPanel_->document()->isEmpty() ? 0 : statusPanel_->blockCount())
        .arg(diagnosticsToggle_->isChecked() ? QStringLiteral("收起") : QStringLiteral("展开")));
}

void HostShell::appendDiagnostic(const QString &summary, const QString &code,
                                 const QString &rawDiagnostic, bool updateSummary,
                                 const QString &operation)
{
    const bool notice = code == "ambiguous_layout" || code == "ambiguous_layout_fallback";
    const bool error = !code.isEmpty() && !notice;
    const QColor ink(error ? "#A8323E" : notice ? "#91460B" : "#05695F");
    const QColor tint(error ? "#FDEBED" : notice ? "#FFF2DB" : "#DDF5EF");
    if (updateSummary) {
        statusSummary_->setText(summary);
        statusSummary_->setProperty("failure", error);
        statusSummary_->style()->unpolish(statusSummary_);
        statusSummary_->style()->polish(statusSummary_);
    }

    // One block per operation. Keep multiline diagnostics intact when evicting old entries.
    auto *document = statusPanel_->document();
    QTextCursor cursor(document);
    if (!document->isEmpty()) {
        cursor.insertBlock();
        cursor.movePosition(QTextCursor::Start);
    }
    const QString result = error ? QStringLiteral("失败")
        : notice ? QStringLiteral("提示") : QStringLiteral("成功");
    QTextCharFormat heading;
    heading.setForeground(ink);
    heading.setProperty(QTextFormat::UserProperty, tint);
    heading.setFontWeight(QFont::DemiBold);
    const QString title = QStringLiteral("  #%1    %2 · %3      %4")
        .arg(++diagnosticNumber_, 2, 10, QLatin1Char('0'))
        .arg(operation.isEmpty() ? QStringLiteral("布局") : operation, result,
             QTime::currentTime().toString("HH:mm:ss"));
    cursor.insertText(title, heading);

    const auto line = [&cursor](QString text, const QColor &color) {
        text.replace("\r\n", "\n").replace(QChar('\r'), QChar('\n'));
        text.replace(QChar::ParagraphSeparator, QChar::LineSeparator);
        text.replace(QChar('\n'), QChar::LineSeparator);
        QTextCharFormat body;
        body.setForeground(color);
        cursor.insertText(QString(QChar::LineSeparator) + text, body);
    };
    line(summary, QColor("#253649"));
    if (!code.isEmpty())
        line((notice ? QStringLiteral("提示码：") : QStringLiteral("错误码：")) + code, ink);
    if (!rawDiagnostic.isEmpty())
        line(QStringLiteral("原始诊断：") + rawDiagnostic, QColor("#526476"));
    cursor.insertText(QString(QChar::LineSeparator));

    if (document->blockCount() > 80) {
        QTextCursor tail(document->lastBlock());
        tail.movePosition(QTextCursor::PreviousCharacter);
        tail.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        tail.removeSelectedText();
    }
    QList<QTextEdit::ExtraSelection> highlights;
    for (auto block = document->begin(); block.isValid(); block = block.next()) {
        QTextEdit::ExtraSelection band;
        band.cursor = QTextCursor(block);
        const auto format = block.begin().fragment().charFormat();
        band.format.setBackground(format.property(QTextFormat::UserProperty).value<QColor>());
        band.format.setProperty(QTextFormat::FullWidthSelection, true);
        highlights.append(band);
    }
    statusPanel_->setExtraSelections(highlights);
    statusPanel_->verticalScrollBar()->setValue(0);
    diagnosticsToggle_->setProperty("hasDetails", true);
    updateDiagnosticTitle();
}

} // namespace a2ui
