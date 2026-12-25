#include "WorkspaceWindow.h"
#include "../features/common/DemoCard.h"
#include "../features/common/Icons.h"
#include "../features/common/PlaceholderList.h"

#include "CalculationRegistration.h"
#include "CalculationService.h"
#include "HostShell.h"
#include "LocalToolsRegistration.h"
#include "MonitoringRegistration.h"
#include "MonitoringService.h"
#include "SurfaceRenderer.h"
#include "WidgetRegistry.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QDialog>
#include <QDrag>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QTimer>
#include <QTextDocument>
#include <QUuid>
#include <QUrlQuery>
#include <memory>
#include <QVBoxLayout>

namespace {

QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject object(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

QByteArray bytes(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QString localTimeText(const QString &value, const QString &format)
{
    QDateTime time = QDateTime::fromString(value, Qt::ISODateWithMs);
    if (!time.isValid()) time = QDateTime::fromString(value, Qt::ISODate);
    return time.isValid() ? time.toLocalTime().toString(format) : value;
}

QPushButton *button(const QString &text, const char *name, QWidget *parent)
{
    QPushButton *result = new QPushButton(text, parent);
    result->setObjectName(QString::fromLatin1(name));
    return result;
}

QLabel *label(const QString &text, QWidget *parent)
{
    QLabel *result = new QLabel(text, parent);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}

class SessionItemDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (!index.data(Qt::UserRole + 2).toBool()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        // The active session keeps its own highlight while another row is browsed.
        painter->save();
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor("#08756D"));
        painter->drawRoundedRect(option.rect.adjusted(0, 1, 0, -1), 6, 6);
        painter->setPen(Qt::white);
        auto font = option.font;
        font.setBold(true);
        painter->setFont(font);
        const auto text = option.rect.adjusted(6, 0, -6, 0);
        painter->drawText(text, Qt::AlignVCenter | Qt::AlignLeft,
                          QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        painter->restore();
    }
};

}

namespace a2ui {

struct WorkspaceWindow::Workbench
{
    WidgetRegistry registry;
    std::unique_ptr<CalculationService> calculation;
    std::unique_ptr<MonitoringService> monitoring;
    std::unique_ptr<HostShell> shell;
};

WorkspaceWindow::WorkspaceWindow(const ComponentCatalog &catalog, QWidget *parent)
    : QWidget(parent), catalog_(catalog), client_(CompositionClientConfig::fromApplication(), this),
      layout_(new QVBoxLayout(this))
{
    setWindowTitle(QStringLiteral("A2UI 动态工作台"));
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
    buildControls();
    connect(&client_, &PersonalDataClient::credentialsExpired, this, [this]() {
        const bool closing = logoutClosing_;
        resetGuest(QStringLiteral("登录已失效，请重新登录。未确认的保存可能尚未写入。"));
        if (closing) {
            allowClose_ = true;
            close();
        }
    });
}

WorkspaceWindow::~WorkspaceWindow() = default;

HostShell *WorkspaceWindow::host() const
{
    return workbench_ ? workbench_->shell.get() : nullptr;
}

bool WorkspaceWindow::initialize()
{
    return replaceWorkspace({}, {}, {});
}

void WorkspaceWindow::buildControls()
{
    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("workspaceHeader"));
    auto *account = new QHBoxLayout(header);
    account->setContentsMargins(20, 12, 20, 12);
    account->setSpacing(10);
    auto *logo = new QLabel(header);
    logo->setPixmap(symbol(Glyph::Brand, QColor("#08756D"), 34));
    account->addWidget(logo);
    auto *brand = new QLabel(QStringLiteral("A2UI"), header);
    brand->setObjectName(QStringLiteral("brandName"));
    account->addWidget(brand);
    auto *title = new QLabel(QStringLiteral("动态工作台"), header);
    title->setObjectName(QStringLiteral("workspaceTitle"));
    account->addWidget(title);
    account->addStretch();
    identity_ = label({}, header);
    identity_->setObjectName(QStringLiteral("personalIdentity"));
    identity_->setWordWrap(false);
    identity_->setMaximumWidth(240);
    identity_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    login_ = button(QStringLiteral("登录"), "workspaceLogin", header);
    login_->setIcon(QIcon(symbol(Glyph::User, Qt::white)));
    login_->setToolTip(QStringLiteral("登录后可保存布局、继续会话和浏览历史"));
    register_ = button(QStringLiteral("注册"), "workspaceRegister", header);
    logout_ = button(QStringLiteral("退出登录"), "workspaceLogout", header);
    account->addWidget(identity_);
    account->addWidget(register_);
    account->addWidget(login_);
    account->addWidget(logout_);
    header->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    layout_->addWidget(header);
    setTabOrder(register_, login_);

    panel_ = new QWidget(this);
    panel_->setObjectName(QStringLiteral("personalPanel"));
    QVBoxLayout *outer = new QVBoxLayout(panel_);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(8);
    feedback_ = label({}, panel_);
    feedback_->setObjectName(QStringLiteral("personalFeedback"));
    outer->addWidget(feedback_);
    feedback_->hide();

    personal_ = new QWidget(panel_);
    personal_->setObjectName(QStringLiteral("personalControls"));
    QVBoxLayout *column = new QVBoxLayout(personal_);
    column->setSpacing(8);
    column->setContentsMargins(0, 0, 0, 0);
    state_ = label({}, personal_);
    state_->setObjectName(QStringLiteral("sessionState"));
    column->addWidget(state_);
    new_ = button(QStringLiteral("新建会话"), "newSession", personal_);
    save_ = button(QStringLiteral("保存布局"), "saveLayout", personal_);
    QHBoxLayout *sessionActions = new QHBoxLayout;
    sessionActions->addWidget(new_);
    sessionActions->addWidget(save_);
    column->addLayout(sessionActions);
    retry_ = button(QStringLiteral("重试保存"), "retrySave", personal_);
    abandon_ = button(QStringLiteral("放弃本次保存"), "abandonSave", personal_);
    column->addWidget(retry_);
    column->addWidget(abandon_);
    QPushButton *toggle = button(QStringLiteral("个人会话、历史与收藏"), "personalToggle", personal_);
    toggle->setIcon(QIcon(symbol(Glyph::History)));
    toggle->setCheckable(true);
    toggle->setChecked(true);
    column->addWidget(toggle);
    QWidget *browsing = new QWidget(personal_);
    browsing->setObjectName(QStringLiteral("personalBrowsing"));
    QVBoxLayout *listLayout = new QVBoxLayout(browsing);
    listLayout->setContentsMargins(0, 0, 0, 0);
    query_ = new QLineEdit(browsing);
    query_->setObjectName(QStringLiteral("sessionQuery"));
    query_->setClearButtonEnabled(true);
    query_->setAccessibleName(QStringLiteral("搜索个人会话"));
    query_->setPlaceholderText(QStringLiteral("按会话名称查询"));
    listLayout->addWidget(query_);
    sessions_ = new PlaceholderList(QStringLiteral("暂无匹配的会话"), browsing);
    sessions_->setObjectName(QStringLiteral("sessionList"));
    sessions_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sessions_->setTextElideMode(Qt::ElideRight);
    sessions_->setAccessibleName(QStringLiteral("个人会话"));
    sessions_->setMinimumHeight(78);
    sessions_->setMaximumHeight(110);
    sessions_->setItemDelegate(new SessionItemDelegate(sessions_));
    listLayout->addWidget(sessions_);
    QHBoxLayout *actions = new QHBoxLayout;
    continue_ = button(QStringLiteral("继续"), "continueSession", browsing);
    browse_ = button(QStringLiteral("查看历史"), "browseSession", browsing);
    remove_ = button(QStringLiteral("删除"), "deleteSession", browsing);
    actions->addWidget(continue_);
    actions->addWidget(browse_);
    actions->addWidget(remove_);
    listLayout->addLayout(actions);
    historyTitle_ = label(QStringLiteral("历史轮次"), browsing);
    historyTitle_->setObjectName(QStringLiteral("historyTitle"));
    listLayout->addWidget(historyTitle_);
    turns_ = new PlaceholderList(QStringLiteral("暂无历史轮次"), browsing);
    turns_->setObjectName(QStringLiteral("turnList"));
    turns_->setAccessibleName(QStringLiteral("历史轮次"));
    turns_->setMinimumHeight(78);
    turns_->setMaximumHeight(110);
    listLayout->addWidget(turns_);
    favoriteTitle_ = label(QStringLiteral("个人收藏"), browsing);
    favoriteTitle_->setObjectName(QStringLiteral("favoriteTitle"));
    listLayout->addWidget(favoriteTitle_);
    favoriteQuery_ = new QLineEdit(browsing);
    favoriteQuery_->setObjectName(QStringLiteral("favoriteQuery"));
    favoriteQuery_->setClearButtonEnabled(true);
    favoriteQuery_->setAccessibleName(QStringLiteral("搜索个人收藏"));
    favoriteQuery_->setPlaceholderText(QStringLiteral("按收藏名称查询"));
    listLayout->addWidget(favoriteQuery_);
    favoriteList_ = new PlaceholderList(QStringLiteral("暂无个人收藏"), browsing);
    favoriteList_->setObjectName(QStringLiteral("favoriteList"));
    favoriteList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    favoriteList_->setTextElideMode(Qt::ElideRight);
    favoriteList_->setAccessibleName(QStringLiteral("个人收藏"));
    favoriteList_->setMinimumHeight(72);
    favoriteList_->setMaximumHeight(110);
    listLayout->addWidget(favoriteList_);
    QHBoxLayout *favoriteActions = new QHBoxLayout;
    deleteFavorite_ = button(QStringLiteral("删除收藏"), "deleteFavorite", browsing);
    favoriteActions->addWidget(deleteFavorite_);
    favoriteActions->addStretch();
    listLayout->addLayout(favoriteActions);
    favoriteName_ = new QLineEdit(browsing);
    favoriteName_->setObjectName(QStringLiteral("favoriteName"));
    favoriteName_->setClearButtonEnabled(true);
    favoriteName_->setMaxLength(80);
    favoriteName_->setAccessibleName(QStringLiteral("收藏名称"));
    favoriteName_->setPlaceholderText(QStringLiteral("收藏名称（可留空）"));
    listLayout->addWidget(favoriteName_);
    favoriteSave_ = button(QStringLiteral("收藏当前布局"), "favoriteLayout", browsing);
    listLayout->addWidget(favoriteSave_);
    column->addWidget(browsing);
    connect(toggle, &QPushButton::toggled, browsing, &QWidget::setVisible);
    outer->addWidget(personal_);

    preview_ = new QWidget(this);
    preview_->setObjectName(QStringLiteral("historyPreview"));
    preview_->setMinimumWidth(230);
    preview_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    QVBoxLayout *previewLayout = new QVBoxLayout(preview_);
    previewLayout->setContentsMargins(12, 12, 12, 12);
    previewLayout->setSpacing(8);
    QHBoxLayout *previewHeader = new QHBoxLayout;
    previewHeader->setSpacing(6);
    previewTitle_ = label(QStringLiteral("布局预览"), preview_);
    previewTitle_->setObjectName(QStringLiteral("previewTitle"));
    previewTitle_->setWordWrap(false);
    previewHeader->addWidget(previewTitle_, 1);
    closePreview_ = button(QStringLiteral("关闭"), "closePreview", preview_);
    closePreview_->setIcon(QIcon(symbol(Glyph::Close, QColor("#526577"), 14)));
    closePreview_->setIconSize(QSize(14, 14));
    closePreview_->setAccessibleName(QStringLiteral("关闭预览"));
    closePreview_->setToolTip(QStringLiteral("关闭只读预览"));
    previewHeader->addWidget(closePreview_, 0, Qt::AlignRight | Qt::AlignVCenter);
    previewLayout->addLayout(previewHeader);
    previewSource_ = label({}, preview_);
    previewSource_->setObjectName(QStringLiteral("previewSource"));
    previewSource_->setWordWrap(false);
    previewLayout->addWidget(previewSource_);
    previewScroll_ = new QScrollArea(preview_);
    previewScroll_->setWidgetResizable(true);
    previewLayout->addWidget(previewScroll_, 1);
    applyPreview_ = button(QStringLiteral("应用到当前工作台"), "applyHistory", preview_);
    previewLayout->addWidget(applyPreview_);
    preview_->hide();

    connect(login_, &QPushButton::clicked, this, [this]() { authenticate(false); });
    connect(register_, &QPushButton::clicked, this, [this]() { authenticate(true); });
    connect(logout_, &QPushButton::clicked, this, [this]() { leave([this]() { logout(false); }); });
    connect(new_, &QPushButton::clicked, this, &WorkspaceWindow::newSession);
    connect(continue_, &QPushButton::clicked, this, &WorkspaceWindow::selectSession);
    connect(remove_, &QPushButton::clicked, this, &WorkspaceWindow::removeSession);
    connect(browse_, &QPushButton::clicked, this, [this]() {
        if (sessions_->currentItem()) browseSession(selectedSession(), sessions_->currentItem()->data(Qt::UserRole + 1).toString());
    });
    connect(sessions_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *) { selectSession(); });
    connect(sessions_, &QListWidget::currentItemChanged, this, [this]() { updateControls(); });
    connect(query_, &QLineEdit::textChanged, this, [this]() { refreshSessions(); });
    connect(turns_, &QListWidget::currentItemChanged, this, [this]() { if (turns_->currentItem()) previewTurn(); });
    connect(favoriteQuery_, &QLineEdit::textChanged, this, [this]() { refreshFavorites(); });
    connect(favoriteList_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        if (item) previewFavorite();
        updateControls();
    });
    connect(favoriteSave_, &QPushButton::clicked, this, &WorkspaceWindow::favoriteCurrent);
    connect(deleteFavorite_, &QPushButton::clicked, this, &WorkspaceWindow::deleteFavorite);
    connect(closePreview_, &QPushButton::clicked, this, &WorkspaceWindow::closePreview);
    connect(applyPreview_, &QPushButton::clicked, this, [this]() {
        if (host() && !previewSurface_.isEmpty() && !host()->isBusy()) {
            previewApplying_ = true;
            const bool started = previewFavorite_ ? host()->applyFavorite(previewSurface_)
                                                  : host()->applyHistory(previewSurface_);
            if (!started) previewApplying_ = false;
            updateControls();
        }
    });
    connect(save_, &QPushButton::clicked, this, &WorkspaceWindow::saveManual);
    connect(retry_, &QPushButton::clicked, this, &WorkspaceWindow::sendPendingSave);
    connect(abandon_, &QPushButton::clicked, this, &WorkspaceWindow::abandonSave);
}

bool WorkspaceWindow::replaceWorkspace(const QByteArray &surface, const QString &session, const QString &title)
{
    std::unique_ptr<Workbench> target(new Workbench);
    QString error;
    for (const QString &module : catalog_.modules) {
        bool registered = false;
        if (module == QStringLiteral("calculation")) {
            target->calculation.reset(new CalculationService(CalculationServiceConfig::fromApplication()));
            registered = registerCalculationWidgets(target->registry, target->calculation.get(), &error);
        } else if (module == QStringLiteral("monitoring")) {
            target->monitoring.reset(new MonitoringService(CompositionClientConfig::fromApplication().baseUrl));
            registered = registerMonitoringWidgets(target->registry, target->monitoring.get(), &error);
        } else if (module == QStringLiteral("local_tools")) {
            registered = registerLocalToolWidgets(target->registry, &error);
        }
        if (!registered) {
            report(error);
            return false;
        }
    }
    if (!catalog_.matches(target->registry, &error)) {
        report(error);
        return false;
    }
    target->shell.reset(new HostShell(target->registry, SurfaceValidator(catalog_.multiplicity), catalog_));
    bool applied;
    if (!surface.isEmpty()) {
        applied = target->shell->restoreSessionSurface(surface).applied;
    } else if (defaultSurface_.isEmpty()) {
        applied = target->shell->restoreDefaultSurface();
        if (applied) defaultSurface_ = target->shell->currentSurfaceJson();
    } else {
        applied = target->shell->applySurface(defaultSurface_).applied;
    }
    if (!applied) {
        report(QStringLiteral("目标工作台无法恢复，") + target->shell->statusSummary()->text());
        return false;
    }

    ++workspaceGeneration_;
    client_.advanceContext();
    closePreview();
    panel_->setParent(this);
    preview_->setParent(this);
    if (host()) layout_->removeWidget(host());
    workbench_ = std::move(target);
    sessionId_ = session;
    sessionTitle_ = title;
    createId_.clear();
    browseId_.clear();
    browseTitle_.clear();
    turns_->clear();
    historyTitle_->setText(QStringLiteral("历史轮次"));
    baseline_ = object(host()->currentSurfaceJson());
    abandonedSave_ = false;
    pendingSave_ = {};
    afterSave_ = {};
    busy_ = false;
    previewApplying_ = false;
    logoutClosing_ = false;

    host()->setPersonalPanel(panel_);
    panel_->show();
    host()->workspaceSplitter()->addWidget(preview_);
    preview_->hide();
    layout_->addWidget(host(), 1);
    host()->show();
    host()->promptInput()->setFocus();
    host()->setCompositionGate([this](const QString &prompt) { compose(prompt); });
    connect(host(), &HostShell::layoutChanged, this, &WorkspaceWindow::updateControls);
    connect(host(), &HostShell::operationChanged, this, [this]() {
        if (!host()->isBusy()) previewApplying_ = false;
        updateControls();
    });
    connect(host(), &HostShell::compositionCommitted, this, [this](const QString &prompt) {
        if (client_.loggedIn() && !sessionId_.isEmpty()) saveTurn(prompt, QStringLiteral("ai"));
    });
    refreshSessions();
    refreshFavorites();
    if (!sessionId_.isEmpty()) browseSession(sessionId_, sessionTitle_);
    updateControls();
    return true;
}

void WorkspaceWindow::setBusy(bool busy)
{
    busy_ = busy;
    if (host()) host()->setExternalBusy(busy_ || !pendingSave_.isEmpty());
    updateControls();
}

bool WorkspaceWindow::dirty() const
{
    return host() && !sessionId_.isEmpty() && (abandonedSave_ || !pendingSave_.isEmpty() || object(host()->currentSurfaceJson()) != baseline_);
}

void WorkspaceWindow::updateControls()
{
    const bool logged = client_.loggedIn();
    const bool idle = host() && !host()->isBusy() && !host()->isDragging() && !busy_;
    const QString identity = logged ? client_.username() : QStringLiteral("访客模式  ·  登录后可保存会话");
    identity_->setText(identity_->fontMetrics().elidedText(identity, Qt::ElideRight, identity_->maximumWidth()));
    identity_->setAccessibleName(identity);
    identity_->setToolTip(Qt::convertFromPlainText(identity));
    panel_->setVisible(logged || !feedback_->text().isEmpty());
    login_->setVisible(!logged);
    login_->setEnabled(idle);
    register_->setVisible(!logged);
    register_->setEnabled(idle);
    logout_->setVisible(logged);
    logout_->setEnabled(idle);
    personal_->setVisible(logged);
    state_->setText(sessionId_.isEmpty() ? QStringLiteral("输入指令开始对话，或保存当前布局")
        : (dirty() ? QStringLiteral("未保存更改") : QStringLiteral("当前会话")) + QStringLiteral("  ·  ")
            + state_->fontMetrics().elidedText(sessionTitle_, Qt::ElideMiddle, 155));
    state_->setToolTip(Qt::convertFromPlainText(sessionTitle_));
    new_->setEnabled(idle);
    save_->setEnabled(idle);
    retry_->setVisible(!pendingSave_.isEmpty());
    abandon_->setVisible(!pendingSave_.isEmpty());
    retry_->setEnabled(!busy_);
    abandon_->setEnabled(!busy_);
    const bool selected = sessions_->currentItem();
    continue_->setEnabled(idle && selected);
    remove_->setEnabled(idle && selected);
    browse_->setEnabled(logged && selected && !busy_ && !previewApplying_);
    turns_->setEnabled(!previewApplying_);
    favoriteQuery_->setEnabled(logged && idle);
    favoriteList_->setEnabled(logged && idle && !previewApplying_);
    favoriteName_->setEnabled(logged && idle);
    favoriteSave_->setEnabled(logged && idle && host() && !host()->currentSurfaceJson().isEmpty());
    deleteFavorite_->setEnabled(logged && idle && favoriteList_->currentItem() && !previewApplying_);
    closePreview_->setEnabled(!previewApplying_);
    applyPreview_->setEnabled(idle && !previewSurface_.isEmpty());
}

void WorkspaceWindow::report(const QString &message)
{
    feedback_->setText(message);
    feedback_->setVisible(!message.isEmpty());
    panel_->setVisible(client_.loggedIn() || !message.isEmpty());
}

void WorkspaceWindow::authenticate(bool registering)
{
    if (!host() || host()->isBusy()) return;
    QDialog *dialog = new QDialog(this);
    dialog->setWindowTitle(registering ? QStringLiteral("注册个人工作台账号") : QStringLiteral("登录个人工作台"));
    dialog->setObjectName(QStringLiteral("accountDialog"));
    dialog->setMinimumWidth(380);
    QFormLayout *form = new QFormLayout(dialog);
    form->setContentsMargins(26, 22, 26, 24);
    form->setVerticalSpacing(14);
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    auto *heading = new QLabel(registering ? QStringLiteral("创建本地账号") : QStringLiteral("登录工作台"), dialog);
    heading->setObjectName(QStringLiteral("dialogTitle"));
    form->addRow(heading);
    auto *hint = label(QStringLiteral("保存当前布局，随时回来继续会话。"), dialog);
    hint->setObjectName(QStringLiteral("dialogHint"));
    form->addRow(hint);
    QLineEdit *name = new QLineEdit(dialog);
    QLineEdit *password = new QLineEdit(dialog);
    name->setObjectName(QStringLiteral("loginUsername"));
    password->setObjectName(QStringLiteral("loginPassword"));
    name->setPlaceholderText(QStringLiteral("输入本地账号"));
    name->setMaxLength(128);
    password->setMaxLength(1024);
    password->setEchoMode(QLineEdit::Password);
    form->addRow(QStringLiteral("账号"), name);
    form->addRow(QStringLiteral("密码"), password);
    QLineEdit *confirmation = nullptr;
    if (registering) {
        password->setPlaceholderText(QStringLiteral("至少 8 个字符"));
        confirmation = new QLineEdit(dialog);
        confirmation->setObjectName(QStringLiteral("registerConfirmation"));
        confirmation->setMaxLength(1024);
        confirmation->setEchoMode(QLineEdit::Password);
        form->addRow(QStringLiteral("确认密码"), confirmation);
    }
    QLabel *feedback = label({}, dialog);
    feedback->setObjectName(QStringLiteral("loginFeedback"));
    feedback->setVisible(false);
    form->addRow(feedback);
    QDialogButtonBox *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    auto *submit = actions->button(QDialogButtonBox::Ok);
    submit->setProperty("primary", true);
    submit->setText(registering ? QStringLiteral("注册并登录") : QStringLiteral("登录"));
    submit->style()->unpolish(submit);
    submit->style()->polish(submit);
    actions->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    form->addRow(actions);

    if (registering) {
        connect(actions, &QDialogButtonBox::accepted, dialog,
                [dialog, name, password, confirmation]() {
            if (name->text().isEmpty() || name->text() != name->text().trimmed()
                    || password->text().size() < 8 || password->text() != confirmation->text()) {
                QMessageBox::warning(dialog, QStringLiteral("请检查注册信息"),
                    QStringLiteral("请输入有效账号、至少 8 个字符的密码，并确认两次密码一致。"));
                return;
            }
            dialog->accept();
        });
        connect(actions, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        const int result = dialog->exec();
        const QString username = name->text();
        const QString secret = password->text();
        dialog->deleteLater();
        if (result != QDialog::Accepted) return;
        setBusy(true);
        const auto completed = [this](int status, const QJsonObject &, const QString &error) {
            setBusy(false);
            if (status != 201) {
                report(error);
                return;
            }
            report(QStringLiteral("注册成功，已登录"));
            refreshSessions();
            refreshFavorites();
        };
        client_.registerAccount(username, secret, completed);
        return;
    }

    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    struct LoginState {
        bool pending = false;
        bool cancelled = false;
    };
    const auto state = std::make_shared<LoginState>();
    QPointer<QDialog> guard(dialog);
    const auto setFeedback = [feedback](const QString &text, const char *kind) {
        feedback->setText(text);
        feedback->setVisible(!text.isEmpty());
        feedback->setProperty("state", kind);
        feedback->style()->unpolish(feedback);
        feedback->style()->polish(feedback);
    };
    connect(actions, &QDialogButtonBox::accepted, dialog,
            [this, guard, state, actions, submit, name, password, setFeedback]() {
        if (!guard || state->pending) return;
        if (name->text().isEmpty() || password->text().isEmpty()) {
            setFeedback(QStringLiteral("请输入账号和密码"), "error");
            return;
        }
        state->pending = true;
        state->cancelled = false;
        submit->setEnabled(false);
        name->setEnabled(false);
        password->setEnabled(false);
        setFeedback(QStringLiteral("正在登录…"), "busy");
        setBusy(true);
        const auto completed = [this, guard, state, submit, name, password, setFeedback]
                (int status, const QJsonObject &, const QString &error) {
            if (!guard || state->cancelled) return;
            state->pending = false;
            setBusy(false);
            if (status != 200) {
                submit->setEnabled(true);
                name->setEnabled(true);
                password->setEnabled(true);
                setFeedback(error.isEmpty()
                    ? QStringLiteral("登录失败，请检查账号和密码后重试") : error, "error");
                password->setFocus();
                password->selectAll();
                return;
            }
            report(QStringLiteral("登录成功"));
            refreshSessions();
            refreshFavorites();
            guard->accept();
        };
        client_.login(name->text(), password->text(), completed);
    });
    connect(actions, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::finished, this, [this, guard, state](int) {
        if (!state->pending) return;
        state->pending = false;
        state->cancelled = true;
        client_.clear();
        setBusy(false);
    });
    dialog->open();
}

void WorkspaceWindow::resetGuest(const QString &message)
{
    client_.clear();
    if (host() && host()->isDragging()) {
        host()->hide();
        QDrag::cancel();
        QTimer::singleShot(20, this, [this, message]() { resetGuest(message); });
        return;
    }
    sessions_->clear();
    query_->clear();
    favoriteList_->clear();
    favoriteName_->clear();
    favoriteQuery_->clear();
    if (!replaceWorkspace({}, {}, {})) {
        // Never retain a personal workspace after credentials are invalidated.
        panel_->hide();
        workbench_.reset();
        allowClose_ = true;
        close();
        return;
    }
    report(message);
}

void WorkspaceWindow::logout(bool closing)
{
    logoutClosing_ = closing;
    setBusy(true);
    client_.request("POST", QStringLiteral("/api/auth/logout"), {},
        [this, closing](int status, const QJsonObject &, const QString &error) {
        logoutClosing_ = false;
        setBusy(false);
        if (status != 204) {
            if ((status != 0 && status < 500) || QMessageBox::question(this, QStringLiteral("退出登录"),
                    error + QStringLiteral("。是否仅结束本地登录？")) != QMessageBox::Yes) {
                report(error);
                return;
            }
        }
        resetGuest(QStringLiteral("已退出登录"));
        if (closing) {
            allowClose_ = true;
            close();
        }
    });
}

QString WorkspaceWindow::sessionPath(const QString &session) const
{
    return QStringLiteral("/api/sessions/") + session;
}

QString WorkspaceWindow::selectedSession() const
{
    return sessions_->currentItem() ? sessions_->currentItem()->data(Qt::UserRole).toString() : QString();
}

void WorkspaceWindow::refreshSessions()
{
    if (!client_.loggedIn()) return;
    const quint64 request = ++listRequest_;
    QUrl url(QStringLiteral("/api/sessions"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), query_->text());
    url.setQuery(query);
    client_.request("GET", url.toString(QUrl::FullyEncoded), {},
        [this, request](int status, const QJsonObject &data, const QString &error) {
        if (request != listRequest_) return;
        if (status != 200) {
            report(error);
            return;
        }
        const QString selected = selectedSession();
        sessions_->clear();
        for (const QJsonValue &value : data.value(QStringLiteral("sessions")).toArray()) {
            const QJsonObject session = value.toObject();
            const QString id = session.value(QStringLiteral("id")).toString();
            QListWidgetItem *item = new QListWidgetItem(session.value(QStringLiteral("title")).toString(), sessions_);
            item->setData(Qt::UserRole, id);
            item->setData(Qt::UserRole + 1, session.value(QStringLiteral("title")).toString());
            item->setToolTip(item->text());
            if (id == sessionId_) {
                item->setData(Qt::UserRole + 2, true);
                item->setText(QStringLiteral("▌") + item->text());
            }
            if (id == (selected.isEmpty() ? sessionId_ : selected)) sessions_->setCurrentItem(item);
        }
        updateControls();
    });
}

void WorkspaceWindow::browseSession(const QString &session, const QString &title)
{
    if (session.isEmpty()) return;
    closePreview();
    browseId_ = session;
    browseTitle_ = title;
    const quint64 request = ++browseRequest_;
    turns_->clear();
    historyTitle_->setText(title + QStringLiteral(" · 历史轮次"));
    client_.request("GET", sessionPath(session), {}, [this, request](int status, const QJsonObject &data, const QString &error) {
        if (request != browseRequest_) return;
        if (status != 200) {
            report(error);
            return;
        }
        for (const QJsonValue &value : data.value(QStringLiteral("turns")).toArray()) {
            const QJsonObject turn = value.toObject();
            QListWidgetItem *item = new QListWidgetItem(QStringLiteral("%1 · %2")
                .arg(turn.value(QStringLiteral("sequence")).toInt()).arg(turn.value(QStringLiteral("input")).toString()), turns_);
            item->setData(Qt::UserRole, turn.value(QStringLiteral("id")).toString());
            item->setData(Qt::UserRole + 1, turn.value(QStringLiteral("sequence")).toInt());
            item->setToolTip(turn.value(QStringLiteral("createdAt")).toString());
        }
    });
}

void WorkspaceWindow::selectSession()
{
    const QString target = selectedSession();
    if (!target.isEmpty() && target != sessionId_) leave([this, target]() { continueSession(target); });
}

void WorkspaceWindow::continueSession(const QString &session)
{
    setBusy(true);
    client_.request("GET", sessionPath(session), {}, [this, session](int status, const QJsonObject &data, const QString &error) {
        if (status != 200) {
            setBusy(false);
            report(error);
            return;
        }
        const QString title = data.value(QStringLiteral("title")).toString();
        const QJsonArray turns = data.value(QStringLiteral("turns")).toArray();
        if (turns.isEmpty()) {
            if (!replaceWorkspace({}, session, title)) setBusy(false);
            return;
        }
        const QString turn = turns.last().toObject().value(QStringLiteral("id")).toString();
        client_.request("GET", sessionPath(session) + QStringLiteral("/turns/") + turn, {},
            [this, session, title](int status, const QJsonObject &data, const QString &error) {
            if (status != 200) {
                setBusy(false);
                report(error);
                return;
            }
            client_.validateSurface(data.value(QStringLiteral("surface")).toObject(),
                [this, session, title](int status, const QJsonObject &validated, const QString &error) {
                if (status != 200) {
                    setBusy(false);
                    report(error);
                    return;
                }
                if (!replaceWorkspace(bytes(validated.value(QStringLiteral("surface")).toObject()), session, title)) setBusy(false);
            });
        });
    });
}

void WorkspaceWindow::newSession()
{
    leave([this]() {
        if (replaceWorkspace({}, {}, {})) report(QStringLiteral("已进入新工作台"));
    });
}

void WorkspaceWindow::removeSession()
{
    const QString target = selectedSession();
    const quint64 generation = workspaceGeneration_;
    if (target.isEmpty() || QMessageBox::question(this, QStringLiteral("删除会话"),
            QStringLiteral("确认删除所选会话及全部历史轮次？")) != QMessageBox::Yes
            || generation != workspaceGeneration_) return;
    Action remove = [this, target]() {
        setBusy(true);
        client_.request("DELETE", sessionPath(target), {}, [this, target](int status, const QJsonObject &, const QString &error) {
            setBusy(false);
            if (status != 204) {
                report(error);
                return;
            }
            if (target == sessionId_) replaceWorkspace({}, {}, {});
            else {
                if (target == browseId_) {
                    ++browseRequest_;
                    closePreview();
                    browseId_.clear();
                    turns_->clear();
                    historyTitle_->setText(QStringLiteral("历史轮次"));
                }
                refreshSessions();
            }
            report(QStringLiteral("会话已删除"));
        });
    };
    if (target == sessionId_) leave(remove); else remove();
}

void WorkspaceWindow::leave(Action action)
{
    if (!host() || host()->isBusy() || host()->isDragging() || busy_) return;
    if (!dirty()) {
        action();
        return;
    }
    const quint64 generation = workspaceGeneration_;
    const QMessageBox::StandardButton answer = QMessageBox::question(this, QStringLiteral("未保存布局"),
        QStringLiteral("当前会话有未保存的布局变化。"), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);
    if (generation != workspaceGeneration_) return;
    if (answer == QMessageBox::Save) {
        afterSave_ = action;
        saveManual();
    } else if (answer == QMessageBox::Discard) {
        action();
    }
}

void WorkspaceWindow::ensureSession(Action action)
{
    if (!sessionId_.isEmpty()) {
        action();
        return;
    }
    if (createId_.isEmpty()) createId_ = uuid();
    setBusy(true);
    client_.request("POST", QStringLiteral("/api/sessions"), {{QStringLiteral("id"), createId_}},
        [this, action](int status, const QJsonObject &data, const QString &error) {
        if (status != 200 || data.value(QStringLiteral("id")).toString() != createId_) {
            setBusy(false);
            report(error.isEmpty() ? QStringLiteral("创建会话响应无效") : error);
            return;
        }
        sessionId_ = createId_;
        sessionTitle_ = data.value(QStringLiteral("title")).toString();
        createId_.clear();
        refreshSessions();
        browseSession(sessionId_, sessionTitle_);
        setBusy(false);
        action();
    });
}

void WorkspaceWindow::compose(const QString &prompt)
{
    if (!host() || host()->isBusy()) return;
    if (!client_.loggedIn() || prompt.trimmed().isEmpty()) {
        host()->composePrompt(prompt);
        return;
    }
    ensureSession([this, prompt]() { host()->composePrompt(prompt); });
}

void WorkspaceWindow::saveManual()
{
    if (!client_.loggedIn() || !host() || host()->isBusy()) return;
    ensureSession([this]() { saveTurn(QStringLiteral("用户手动布局"), QStringLiteral("manual")); });
}

void WorkspaceWindow::saveTurn(const QString &input, const QString &source)
{
    pendingSave_ = {{QStringLiteral("id"), uuid()}, {QStringLiteral("input"), input},
                    {QStringLiteral("source"), source}, {QStringLiteral("surface"), object(host()->currentSurfaceJson())}};
    sendPendingSave();
}

void WorkspaceWindow::sendPendingSave()
{
    if (pendingSave_.isEmpty() || busy_ || sessionId_.isEmpty()) return;
    setBusy(true);
    report(QStringLiteral("布局已应用，正在保存…"));
    client_.request("POST", sessionPath(sessionId_) + QStringLiteral("/turns"), pendingSave_,
        [this](int status, const QJsonObject &data, const QString &error) {
        if (status != 200 || data.value(QStringLiteral("id")) != pendingSave_.value(QStringLiteral("id"))) {
            setBusy(false);
            report(QStringLiteral("布局已应用，保存失败。") + error);
            return;
        }
        baseline_ = pendingSave_.value(QStringLiteral("surface")).toObject();
        abandonedSave_ = false;
        pendingSave_ = {};
        setBusy(false);
        report(QStringLiteral("布局已保存"));
        refreshSessions();
        if (browseId_ == sessionId_ || browseId_.isEmpty()) browseSession(sessionId_, sessionTitle_);
        Action action = afterSave_;
        afterSave_ = {};
        if (action) action();
    });
}

void WorkspaceWindow::abandonSave()
{
    if (busy_ || pendingSave_.isEmpty()) return;
    abandonedSave_ = true;
    pendingSave_ = {};
    afterSave_ = {};
    setBusy(false);
    report(QStringLiteral("已放弃本次保存，当前布局保留"));
}

void WorkspaceWindow::previewTurn()
{
    if (browseId_.isEmpty() || !turns_->currentItem()) return;
    const QString turn = turns_->currentItem()->data(Qt::UserRole).toString();
    const int sequence = turns_->currentItem()->data(Qt::UserRole + 1).toInt();
    favoriteList_->setCurrentRow(-1);
    showPreview(QStringLiteral("历史预览"),
                QStringLiteral("第 %1 轮 · 会话：%2").arg(sequence).arg(browseTitle_), false);
    const quint64 request = previewRequest_;
    client_.request("GET", sessionPath(browseId_) + QStringLiteral("/turns/") + turn, {},
        [this, request](int status, const QJsonObject &data, const QString &error) {
        if (request != previewRequest_) return;
        if (status != 200) {
            showPreviewError(error);
            return;
        }
        client_.validateSurface(data.value(QStringLiteral("surface")).toObject(),
            [this, request](int status, const QJsonObject &data, const QString &error) {
            if (request != previewRequest_) return;
            if (status != 200) {
                showPreviewError(error);
                return;
            }
            renderPreview(bytes(data.value(QStringLiteral("surface")).toObject()));
        });
    });
}

void WorkspaceWindow::previewFavorite()
{
    QListWidgetItem *item = favoriteList_->currentItem();
    if (!item || !client_.loggedIn()) return;
    const QString id = item->data(Qt::UserRole).toString();
    if (id.isEmpty()) return;
    const QString name = item->data(Qt::UserRole + 1).toString();
    turns_->setCurrentRow(-1);
    previewFavoriteId_ = id;
    showPreview(QStringLiteral("收藏预览"), QStringLiteral("收藏：%1").arg(name), true);
    const quint64 request = previewRequest_;
    client_.request("GET", QStringLiteral("/api/favorites/") + id, {},
        [this, request](int status, const QJsonObject &data, const QString &error) {
        if (request != previewRequest_) return;
        if (status != 200) {
            showPreviewError(error);
            return;
        }
        const QString name = data.value(QStringLiteral("name")).toString();
        const QString created = localTimeText(data.value(QStringLiteral("createdAt")).toString(),
                                              QStringLiteral("yyyy-MM-dd HH:mm"));
        setPreviewSource(QStringLiteral("收藏：%1 · 创建于 %2").arg(name, created));
        client_.validateSurface(data.value(QStringLiteral("surface")).toObject(),
            [this, request](int status, const QJsonObject &data, const QString &error) {
            if (request != previewRequest_) return;
            if (status != 200) {
                showPreviewError(error);
                return;
            }
            renderPreview(bytes(data.value(QStringLiteral("surface")).toObject()));
        });
    });
}

void WorkspaceWindow::refreshFavorites()
{
    if (!client_.loggedIn()) return;
    const quint64 request = ++favoriteListRequest_;
    QUrl url(QStringLiteral("/api/favorites"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("q"), favoriteQuery_->text());
    url.setQuery(query);
    client_.request("GET", url.toString(QUrl::FullyEncoded), {},
        [this, request](int status, const QJsonObject &data, const QString &error) {
        if (request != favoriteListRequest_) return;
        if (status != 200) {
            report(error);
            return;
        }
        const QString selected = favoriteList_->currentItem()
            ? favoriteList_->currentItem()->data(Qt::UserRole).toString() : QString();
        const QSignalBlocker blocker(favoriteList_);
        favoriteList_->clear();
        for (const QJsonValue &value : data.value(QStringLiteral("favorites")).toArray()) {
            const QJsonObject favorite = value.toObject();
            const QString id = favorite.value(QStringLiteral("id")).toString();
            const QString name = favorite.value(QStringLiteral("name")).toString();
            const QString rawCreated = favorite.value(QStringLiteral("createdAt")).toString();
            const QString when = localTimeText(rawCreated, QStringLiteral("MM-dd HH:mm"));
            QListWidgetItem *item = new QListWidgetItem(QStringLiteral("%1  ·  %2").arg(name, when), favoriteList_);
            item->setData(Qt::UserRole, id);
            item->setData(Qt::UserRole + 1, name);
            item->setToolTip(QStringLiteral("%1\n收藏于 %2\nID：%3").arg(name, when, id));
            if (id == selected) favoriteList_->setCurrentItem(item);
        }
        updateControls();
    });
}

void WorkspaceWindow::favoriteCurrent()
{
    if (!client_.loggedIn() || !host() || host()->isBusy() || busy_) return;
    const QByteArray surface = host()->currentSurfaceJson();
    if (surface.isEmpty()) {
        report(QStringLiteral("当前没有可收藏的有效布局。"));
        return;
    }
    const QString id = uuid();
    const QJsonObject payload{{QStringLiteral("id"), id},
        {QStringLiteral("name"), favoriteName_->text()},
        {QStringLiteral("surface"), object(surface)}};
    setBusy(true);
    report(QStringLiteral("正在收藏当前布局…"));
    client_.request("POST", QStringLiteral("/api/favorites"), payload,
        [this, id](int status, const QJsonObject &data, const QString &error) {
        setBusy(false);
        if (status != 200 || data.value(QStringLiteral("id")).toString() != id) {
            report(QStringLiteral("收藏失败。") + (error.isEmpty() ? QStringLiteral("布局未保存。") : error));
            return;
        }
        favoriteName_->clear();
        report(QStringLiteral("已收藏当前布局"));
        refreshFavorites();
    });
}

void WorkspaceWindow::deleteFavorite()
{
    QListWidgetItem *item = favoriteList_->currentItem();
    if (!item || !client_.loggedIn() || busy_ || !host() || host()->isBusy()) return;
    const QString id = item->data(Qt::UserRole).toString();
    const QString name = item->data(Qt::UserRole + 1).toString();
    if (id.isEmpty()) return;
    if (QMessageBox::question(this, QStringLiteral("删除收藏"),
            QStringLiteral("确认删除收藏“%1”？").arg(name)) != QMessageBox::Yes) return;
    setBusy(true);
    client_.request("DELETE", QStringLiteral("/api/favorites/") + id, {},
        [this, id](int status, const QJsonObject &, const QString &error) {
        setBusy(false);
        if (status != 204) {
            report(error);
            return;
        }
        if (previewFavorite_ && previewFavoriteId_ == id) closePreview();
        report(QStringLiteral("收藏已删除"));
        refreshFavorites();
    });
}

void WorkspaceWindow::renderPreview(const QByteArray &surface)
{
    WidgetRegistry cards;
    QHash<QString, QString> displayNames;
    for (const ComponentDescription &component : catalog_.components) {
        const QString name = component.displayName;
        displayNames.insert(component.type, name);
        const Glyph glyph = componentGlyph(component.type);
        const QColor ink = component.type.startsWith(QStringLiteral("Alarm"))
            ? QColor("#AD5413") : QColor("#08756D");
        cards.registerFactory(component.type, [name, glyph, ink](QWidget *parent) {
            QWidget *card = new QWidget(parent);
            card->setObjectName(QStringLiteral("previewCard"));
            card->setAttribute(Qt::WA_StyledBackground, true);
            auto *layout = new QHBoxLayout(card);
            layout->setContentsMargins(8, 6, 8, 6);
            layout->setSpacing(6);
            auto *icon = new QLabel(card);
            icon->setObjectName(QStringLiteral("previewCardIcon"));
            icon->setPixmap(symbol(glyph, ink, 16));
            icon->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            auto *text = new QLabel(name, card);
            text->setObjectName(QStringLiteral("previewCardText"));
            text->setTextFormat(Qt::PlainText);
            text->setWordWrap(true);
            layout->addWidget(icon, 0, Qt::AlignTop);
            layout->addWidget(text, 1);
            return card;
        });
    }
    QWidget *canvas = new QWidget;
    canvas->setObjectName(QStringLiteral("surfaceCanvas"));
    SurfaceRenderer renderer(canvas, &cards, SurfaceValidator(catalog_.multiplicity));
    const SurfaceApplyResult result = renderer.apply(surface);
    if (!result.applied) {
        delete canvas;
        showPreviewError(result.diagnostics.join(QStringLiteral("\n")));
        return;
    }
    const QJsonObject document = object(surface);
    QHash<QString, QJsonObject> nodes;
    for (const QJsonValue &value : document.value(QStringLiteral("nodes")).toArray()) {
        const QJsonObject node = value.toObject();
        nodes.insert(node.value(QStringLiteral("id")).toString(), node);
    }
    QHash<QString, int> totals;
    QHash<QString, int> ordinals;
    QHash<QString, int> nodeOrdinal;
    std::function<void(const QString &)> visit = [&](const QString &id) {
        const QJsonObject node = nodes.value(id);
        const QString type = node.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("Row") || type == QStringLiteral("Column")) {
            for (const QJsonValue &child : node.value(QStringLiteral("children")).toArray())
                visit(child.toString());
        } else if (!type.isEmpty()) {
            nodeOrdinal.insert(id, ++ordinals[type]);
            ++totals[type];
        }
    };
    visit(document.value(QStringLiteral("root")).toString());
    for (QWidget *card : canvas->findChildren<QWidget *>(QStringLiteral("previewCard"))) {
        const QString id = card->property("a2uiNodeId").toString();
        if (id.isEmpty()) continue;
        const QString type = nodes.value(id).value(QStringLiteral("type")).toString();
        const QString name = displayNames.value(type);
        const int ordinal = nodeOrdinal.value(id);
        const bool multiple = totals.value(type) > 1;
        const QString label = multiple && ordinal > 0
            ? QStringLiteral("%1 · %2").arg(name).arg(ordinal) : name;
        QLabel *text = card->findChild<QLabel *>(QStringLiteral("previewCardText"));
        if (text) text->setText(label);
        card->setToolTip(QStringLiteral("组件 ID：%1").arg(id));
        card->setAccessibleName(QStringLiteral("%1 · 组件 ID %2").arg(label, id));
    }
    canvas->setMaximumHeight(qMax(200, canvas->sizeHint().height()));
    previewScroll_->setWidget(canvas);
    previewSurface_ = surface;
    updateControls();
}

void WorkspaceWindow::showPreview(const QString &title, const QString &source, bool favorite)
{
    ++previewRequest_;
    previewSurface_.clear();
    previewFavorite_ = favorite;
    if (!favorite) previewFavoriteId_.clear();
    delete previewScroll_->takeWidget();
    QLabel *loading = label(QStringLiteral("正在加载布局…"), previewScroll_);
    loading->setObjectName(QStringLiteral("previewMessage"));
    loading->setAlignment(Qt::AlignCenter);
    previewScroll_->setWidget(loading);
    previewTitle_->setText(title);
    previewTitle_->setToolTip(title);
    setPreviewSource(source);
    showPreviewPane();
    updateControls();
}

void WorkspaceWindow::showPreviewPane()
{
    preview_->show();
    if (!host() || !host()->workspaceSplitter()) return;
    QSplitter *splitter = host()->workspaceSplitter();
    const int total = splitter->width();
    if (total <= 0) return;
    const QList<int> sizes = splitter->sizes();
    const int control = sizes.value(0, 304);
    int preview = qBound(230, total * 32 / 100, 420);
    preview = qMin(preview, qMax(230, total - control - 360));
    const int stage = qMax(360, total - control - preview);
    splitter->setSizes(QList<int>() << control << stage << preview);
    QTimer::singleShot(0, this, &WorkspaceWindow::elidePreviewSource);
    elidePreviewSource();
}

void WorkspaceWindow::setPreviewSource(const QString &source)
{
    previewSourceFull_ = source;
    previewSource_->setToolTip(Qt::convertFromPlainText(source));
    previewSource_->setAccessibleName(source);
    elidePreviewSource();
}

void WorkspaceWindow::elidePreviewSource()
{
    if (!previewSource_) return;
    const int width = qMax(120, preview_->width() - 28);
    previewSource_->setText(previewSource_->fontMetrics().elidedText(
        previewSourceFull_, Qt::ElideRight, width));
}

void WorkspaceWindow::showPreviewError(const QString &message)
{
    previewSurface_.clear();
    delete previewScroll_->takeWidget();
    QLabel *text = label(message.isEmpty() ? QStringLiteral("预览加载失败，请重试。") : message,
                         previewScroll_);
    text->setObjectName(QStringLiteral("previewMessage"));
    text->setAlignment(Qt::AlignCenter);
    previewScroll_->setWidget(text);
    preview_->show();
    updateControls();
}

void WorkspaceWindow::closePreview()
{
    ++previewRequest_;
    previewSurface_.clear();
    previewFavoriteId_.clear();
    previewFavorite_ = false;
    delete previewScroll_->takeWidget();
    preview_->hide();
    turns_->setCurrentRow(-1);
    favoriteList_->setCurrentRow(-1);
    updateControls();
}

void WorkspaceWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    elidePreviewSource();
}

void WorkspaceWindow::closeEvent(QCloseEvent *event)
{
    if (allowClose_ || !client_.loggedIn()) {
        event->accept();
        return;
    }
    event->ignore();
    leave([this]() { logout(true); });
}

}
