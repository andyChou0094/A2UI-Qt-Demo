#include "WorkspaceWindow.h"
#include "HostShell.h"
#include "Theme.h"
#include "LocalToolWidgets.h"
#include "CalculationWidgets.h"
#include "ControlledHttpServer.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTimer>
#include <vector>
#include <memory>
#include <QtTest>

using namespace a2ui;

namespace {

QByteArray loginResponse(const QString &token, int seconds = 60)
{
    return QJsonDocument(QJsonObject{{"token", token},
        {"expiresAt", QDateTime::currentDateTimeUtc().addSecs(seconds).toString(Qt::ISODateWithMs)},
        {"user", QJsonObject{{"id", "test"}, {"username", "test"}}}}).toJson();
}

QPushButton *action(QWidget &window, const char *name)
{
    return window.findChild<QPushButton *>(QString::fromLatin1(name));
}

QListWidget *list(QWidget &window, const char *name)
{
    return window.findChild<QListWidget *>(QString::fromLatin1(name));
}

QLabel *message(QWidget &window)
{
    return window.findChild<QLabel *>("personalFeedback");
}

QListWidgetItem *favoriteItem(QListWidget *list, const QString &name)
{
    for (int index = 0; index < list->count(); ++index)
        if (list->item(index)->data(Qt::UserRole + 1).toString() == name) return list->item(index);
    return nullptr;
}

QWidget *nodeWidget(QWidget *host, const QString &id)
{
    for (QWidget *widget : host->findChildren<QWidget *>())
        if (widget->property("a2uiNodeId").toString() == id) return widget;
    return nullptr;
}

QByteArray fixture(const QString &relative)
{
    QString path = relative;
    const QString root = qEnvironmentVariable("A2UI_TEST_SOURCE_ROOT");
    if (!root.isEmpty()) path = root + QStringLiteral("/") + relative;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) && path != relative) {
        file.setFileName(relative);
        if (!file.open(QIODevice::ReadOnly)) return {};
    }
    return file.readAll();
}

QString longFavoriteName()
{
    return QString(60, QChar(0x957F)) + QStringLiteral("长名称收藏测试");
}

QByteArray longFavoriteSurface()
{
    QJsonArray children;
    QJsonArray nodes;
    for (int index = 0; index < 24; ++index) {
        const QString id = QStringLiteral("calculator-%1").arg(index);
        children.append(id);
        nodes.append(QJsonObject{{"id", id}, {"type", "Calculator"}});
    }
    nodes.prepend(QJsonObject{{"id", "root"}, {"type", "Column"}, {"children", children}});
    const QJsonObject document{{"version", "0.1"}, {"surfaceId", "main"},
                               {"root", "root"}, {"nodes", nodes}};
    return QJsonDocument(document).toJson(QJsonDocument::Compact);
}

QSet<QString> previewCardTexts(QWidget *preview)
{
    QSet<QString> result;
    for (QWidget *card : preview->findChildren<QWidget *>(QStringLiteral("previewCard"))) {
        QLabel *text = card->findChild<QLabel *>(QStringLiteral("previewCardText"));
        if (text) result.insert(text->text());
    }
    return result;
}

bool previewHasRealWidgets(QWidget *preview)
{
    return !preview->findChildren<Calculator *>().isEmpty()
        || !preview->findChildren<NotePad *>().isEmpty();
}

void screenshot(QWidget &window, const QString &name)
{
    QCoreApplication::processEvents();
    const QString path = qEnvironmentVariable("A2UI_WORKSPACE_TEST_SCREENSHOTS");
    if (!path.isEmpty()) {
        QDir().mkpath(path);
        QVERIFY(window.grab().save(QDir(path).filePath(name + ".png")));
    }
}

int lastRequestIndex(ControlledHttpServer &server, const QByteArray &prefix)
{
    for (int index = server.requests.size() - 1; index >= 0; --index)
        if (server.requests.at(index).bytes.startsWith(prefix)) return index;
    return -1;
}

void login(WorkspaceWindow &window, const QString &name, const QString &password)
{
    QTimer::singleShot(0, &window, [&window, name, password]() {
        QDialog *dialog = window.findChild<QDialog *>();
        if (!dialog) return;
        screenshot(*dialog, "login");
        dialog->findChild<QLineEdit *>("loginUsername")->setText(name);
        dialog->findChild<QLineEdit *>("loginPassword")->setText(password);
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    action(window, "workspaceLogin")->click();
}

void registerAccount(WorkspaceWindow &window, const QString &name, const QString &password)
{
    QTimer::singleShot(0, &window, [&window, name, password]() {
        QDialog *dialog = window.findChild<QDialog *>();
        if (!dialog) return;
        screenshot(*dialog, "register");
        dialog->findChild<QLineEdit *>("loginUsername")->setText(name);
        dialog->findChild<QLineEdit *>("loginPassword")->setText(password);
        dialog->findChild<QLineEdit *>("registerConfirmation")->setText(password);
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    action(window, "workspaceRegister")->click();
}

void answer(WorkspaceWindow &window, QMessageBox::StandardButton button)
{
    QTimer::singleShot(0, &window, [&window, button]() {
        QMessageBox *box = window.findChild<QMessageBox *>();
        if (box && box->button(button)) box->button(button)->click();
    });
}

bool configureFor(ComponentCatalog *catalog, const QUrl &url)
{
    qApp->setProperty("a2ui.compositionApiBaseUrl", url);
    qApp->setProperty("a2ui.calculationApiBaseUrl", url);
    qApp->setProperty("a2ui.compositionApiTimeoutMs", 5000);
    applyHostTheme(qApp);
    QString error;
    if (!ComponentCatalog::load(catalog, &error)) return false;
    qApp->setProperty("a2ui.catalogDigest", catalog->digest);
    qApp->setProperty("a2ui.defaultPreset", catalog->defaultPreset);
    return true;
}

bool configure(ComponentCatalog *catalog)
{
    return configureFor(catalog, QUrl(qEnvironmentVariable("A2UI_WORKSPACE_TEST_URL")));
}

}

class WorkspaceWindowTest : public QObject
{
    Q_OBJECT
private slots:
    void clientContextIsolation()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        PersonalDataClient client(CompositionClientConfig(server.baseUrl(), 3000));
        int callbacks = 0;
        int expired = 0;
        connect(&client, &PersonalDataClient::credentialsExpired, this, [&]() { ++expired; });
        client.login("old", "password", [&](int status, const QJsonObject &, const QString &) {
            QCOMPARE(status, 200);
            ++callbacks;
        });
        QTRY_COMPARE(server.count("POST /api/auth/login "), 1);
        QVERIFY(server.reply(0, loginResponse("token-old")));
        QTRY_VERIFY(client.loggedIn());
        client.request("GET", "/api/sessions", {}, [&](int, const QJsonObject &, const QString &) { ++callbacks; });
        QTRY_COMPARE(server.count("GET /api/sessions "), 1);
        QVERIFY(server.requests.at(1).bytes.toLower().contains("authorization: bearer token-old"));
        client.advanceContext();
        client.login("new", "password", [&](int status, const QJsonObject &, const QString &) {
            QCOMPARE(status, 200);
            ++callbacks;
        });
        QTRY_COMPARE(server.count("POST /api/auth/login "), 2);
        QVERIFY(server.reply(2, loginResponse("token-new")));
        QTRY_COMPARE(callbacks, 2);
        client.validateSurface({}, [&](int status, const QJsonObject &, const QString &) {
            QCOMPARE(status, 200);
            ++callbacks;
        });
        QTRY_COMPARE(server.count("POST /surface/import "), 1);
        QVERIFY(!server.requests.at(3).bytes.toLower().contains("authorization:"));
        QVERIFY(server.reply(3, "{}"));
        QTRY_COMPARE(callbacks, 3);
        client.request("GET", "/api/sessions", {}, [&](int, const QJsonObject &, const QString &) { QFAIL("expired result reached caller"); });
        QTRY_COMPARE(server.count("GET /api/sessions "), 2);
        QVERIFY(server.reply(4, "{}", "401 Unauthorized"));
        QTRY_COMPARE(expired, 1);
        QVERIFY(!client.loggedIn());
    }

    void registrationFlow()
    {
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        const QString password = qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD");
        QVERIFY(password.size() >= 8);
        QPointer<HostShell> guest = window.host();
        QVERIFY(action(window, "workspaceRegister")->isVisible());
        registerAccount(window, "registered-test", password);
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
        QVERIFY(!action(window, "workspaceRegister")->isVisible());
        QCOMPARE(window.host(), guest.data());
        QCOMPARE(window.findChild<QLabel *>("personalIdentity")->text(), QStringLiteral("registered-test"));
        auto *sessions = list(window, "sessionList");
        QTRY_COMPARE(sessions->count(), 0);
        action(window, "saveLayout")->click();
        QTRY_COMPARE(list(window, "turnList")->count(), 1);
        QTRY_COMPARE(sessions->count(), 1);
        action(window, "workspaceLogout")->click();
        QTRY_VERIFY(action(window, "workspaceRegister")->isVisible());
        registerAccount(window, "registered-test", password + "other");
        QTRY_VERIFY(message(window)->text().contains(QStringLiteral("账号已存在")));
        QVERIFY(action(window, "workspaceLogin")->isVisible());
        QVERIFY(!action(window, "saveLayout")->isVisible());
        login(window, "registered-test", password);
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
        QTRY_COMPARE(sessions->count(), 1);
        action(window, "workspaceLogout")->click();
        QTRY_VERIFY(action(window, "workspaceRegister")->isVisible());
    }

    void jointLifecycle()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        const QString password = qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD");
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        QTest::qWait(100);
        QVERIFY(action(window, "workspaceLogin")->isVisible());
        QVERIFY(!action(window, "saveLayout")->isVisible());
        const auto *loginButton = action(window, "workspaceLogin");
        const auto corner = loginButton->mapTo(&window, loginButton->rect().topRight());
        QVERIFY(window.width() - corner.x() <= 30);
        QVERIFY(corner.y() < 30);
        screenshot(window, "guest");
        auto *guest = window.host();
        guest->promptInput()->setText(QStringLiteral("正常编排"));
        guest->composeButton()->click();
        QTRY_VERIFY(!guest->isBusy());
        QCOMPARE(guest->progressLabel()->text(), QStringLiteral("编排成功"));
        QVERIFY(guest->restoreDefaultSurface());
        guest->diagnosticsToggle()->click();
        QCOMPARE(guest->statusPanel()->blockCount(), 3);
        screenshot(window, "guest-diagnostics");
        guest->diagnosticsToggle()->click();
        login(window, "alice", password);
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
        QCOMPARE(window.host(), guest);
        QVERIFY(window.host()->currentSurfaceJson().size() > 0);
        auto *sessions = list(window, "sessionList");
        auto *turns = list(window, "turnList");
        QTRY_COMPARE(sessions->count(), 0);
        screenshot(window, "logged-in-empty");

        // A committed creation with a lost response must reuse its original UUID.
        action(window, "saveLayout")->click();
        QTRY_VERIFY(message(window)->text().contains(QStringLiteral("模拟创建回包丢失")));
        QTRY_VERIFY(action(window, "saveLayout")->isEnabled());
        action(window, "saveLayout")->click();
        QTRY_COMPARE(sessions->count(), 1);
        QTRY_COMPARE(turns->count(), 1);
        const QString firstSession = sessions->item(0)->data(Qt::UserRole).toString();
        QTRY_VERIFY(action(window, "saveLayout")->isEnabled());

        QPointer<NotePad> note = window.host()->findChild<NotePad *>();
        QVERIFY(note);
        note->setText(QStringLiteral("只在当前工作台"));
        const int before = window.host()->statusPanel()->blockCount();
        window.host()->promptInput()->setText(QStringLiteral("近似布局"));
        window.host()->composeButton()->click();
        QTRY_COMPARE(turns->count(), 2);
        QCOMPARE(window.host()->findChild<NotePad *>(), note.data());
        QCOMPARE(note->text(), QStringLiteral("只在当前工作台"));
        window.host()->promptInput()->setText(QStringLiteral("备用布局"));
        window.host()->composeButton()->click();
        QTRY_COMPARE(turns->count(), 3);
        QCOMPARE(window.host()->statusPanel()->blockCount(), before + 2);
        window.host()->promptInput()->setText(QStringLiteral("拒绝请求"));
        window.host()->composeButton()->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QCOMPARE(turns->count(), 3);
        window.host()->diagnosticsToggle()->click();
        screenshot(window, "diagnostics");
        window.host()->diagnosticsToggle()->click();

        window.host()->promptInput()->setText(QStringLiteral("保存回包丢失"));
        window.host()->composeButton()->click();
        QTRY_VERIFY(action(window, "retrySave")->isVisible());
        QTRY_VERIFY(action(window, "retrySave")->isEnabled());
        QVERIFY(!action(window, "newSession")->isEnabled());
        const QByteArray savedSurface = window.host()->currentSurfaceJson();
        action(window, "retrySave")->click();
        QTRY_COMPARE(turns->count(), 4);
        QTRY_VERIFY(action(window, "saveLayout")->isEnabled());
        QCOMPARE(window.host()->currentSurfaceJson(), savedSurface);

        turns->setCurrentRow(0);
        QWidget *preview = window.findChild<QWidget *>("historyPreview");
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        QVERIFY(preview->isVisible());
        QVERIFY(preview->findChildren<NotePad *>().isEmpty());
        QCOMPARE(window.host()->findChild<NotePad *>(), note.data());
        QCOMPARE(window.host()->currentSurfaceJson(), savedSurface);
        screenshot(window, "history-preview");
        action(window, "closePreview")->click();
        QVERIFY(!preview->isVisible());
        for (int row : {1, 0}) {
            turns->setCurrentRow(row);
            QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
            action(window, "closePreview")->click();
        }
        QCOMPARE(window.host()->currentSurfaceJson(), savedSurface);

        // Layout edits remain transient until an explicit save or a successful AI operation.
        QVERIFY(window.host()->restoreDefaultSurface());
        QVERIFY(window.host()->addComponent(QStringLiteral("Clock")));
        QTRY_VERIFY(!window.host()->isBusy());
        QCOMPARE(turns->count(), 4);
        QPointer<HostShell> old = window.host();
        answer(window, QMessageBox::Cancel);
        action(window, "newSession")->click();
        QCOMPARE(window.host(), old.data());
        answer(window, QMessageBox::Discard);
        action(window, "newSession")->click();
        QTRY_VERIFY(old.isNull());
        QVERIFY(note.isNull());
        QVERIFY(window.host()->findChild<NotePad *>()->text().isEmpty());
        QTRY_COMPARE(sessions->count(), 1);
        QCOMPARE(turns->count(), 0);
        QTRY_VERIFY(action(window, "saveLayout")->isEnabled());

        // Applying history in an empty workspace does not create a record.
        sessions->setCurrentRow(0);
        action(window, "browseSession")->click();
        QTRY_COMPARE(turns->count(), 4);
        turns->setCurrentRow(1);
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        action(window, "applyHistory")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QCOMPARE(sessions->count(), 1);
        QCOMPARE(turns->count(), 4);
        action(window, "closePreview")->click();
        window.host()->promptInput()->setText(QStringLiteral("正常编排"));
        window.host()->composeButton()->click();
        QTRY_COMPARE(sessions->count(), 2);
        QTRY_COMPARE(turns->count(), 1);
        const QString secondSession = sessions->item(0)->data(Qt::UserRole).toString();
        QVERIFY(secondSession != firstSession);
        QVERIFY(sessions->item(0)->text().startsWith(QStringLiteral("▌")));
        // Continue the original session, restore last snapshot and independent component state.
        sessions->setCurrentRow(1);
        old = window.host();
        action(window, "continueSession")->click();
        QTRY_VERIFY(old.isNull());
        QTRY_COMPARE(turns->count(), 4);
        QVERIFY(sessions->item(1)->text().startsWith(QStringLiteral("▌")));
        QCOMPARE(window.host()->currentSurfaceJson(), savedSurface);

        // Browse other session while original remains active, then apply and save only to original.
        sessions->setCurrentRow(1);
        action(window, "browseSession")->click();
        sessions->setCurrentRow(0);
        action(window, "browseSession")->click();
        QTRY_COMPARE(turns->count(), 1);
        QTest::qWait(500);
        QCOMPARE(turns->count(), 1);
        turns->setCurrentRow(0);
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        action(window, "applyHistory")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QVERIFY(sessions->item(1)->text().startsWith(QStringLiteral("▌")));
        action(window, "saveLayout")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QTRY_VERIFY(message(window)->text().contains(QStringLiteral("布局已保存")));
        QCOMPARE(turns->count(), 1);

        // The delayed history read cannot enter the next identity.
        sessions->setCurrentRow(0);
        action(window, "browseSession")->click();
        // Logout clears the personal workbench, and a second account sees no Alice records.
        old = window.host();
        action(window, "workspaceLogout")->click();
        QTRY_VERIFY(old.isNull());
        QTRY_VERIFY(action(window, "workspaceLogin")->isVisible());
        QVERIFY(!action(window, "saveLayout")->isVisible());
        login(window, "bob", password);
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
        QTRY_COMPARE(sessions->count(), 0);
        action(window, "saveLayout")->click();
        QTRY_COMPARE(sessions->count(), 1);
        QTRY_COMPARE(turns->count(), 1);
        QVERIFY(window.host()->addComponent(QStringLiteral("Clock")));
        QTRY_VERIFY(!window.host()->isBusy());
        old = window.host();
        answer(window, QMessageBox::Save);
        action(window, "newSession")->click();
        QTRY_VERIFY(old.isNull());
        QTRY_COMPARE(sessions->count(), 1);
        sessions->setCurrentRow(0);
        action(window, "continueSession")->click();
        QTRY_COMPARE(turns->count(), 2);
        answer(window, QMessageBox::Yes);
        action(window, "deleteSession")->click();
        QTRY_COMPARE(sessions->count(), 0);
        QVERIFY(window.findChild<QLabel *>("sessionState")->text().contains(QStringLiteral("开始对话")));
        action(window, "workspaceLogout")->click();
        QTRY_VERIFY(action(window, "workspaceLogin")->isVisible());
    }

    void restartRecovery()
    {
        QVERIFY(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"));
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "alice", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
        auto *sessions = list(window, "sessionList");
        QTRY_COMPARE(sessions->count(), 2);
        auto *query = window.findChild<QLineEdit *>("sessionQuery");
        query->setText(QStringLiteral("无匹配会话"));
        QTRY_COMPARE(sessions->count(), 0);
        query->clear();
        QTRY_COMPARE(sessions->count(), 2);
        sessions->setCurrentRow(0);
        QTRY_VERIFY(action(window, "continueSession")->isEnabled());
        QApplication::setActiveWindow(&window);
        action(window, "continueSession")->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(action(window, "continueSession")->hasFocus());
        QTest::keyClick(action(window, "continueSession"), Qt::Key_Space);
        QTRY_COMPARE(list(window, "turnList")->count(), 5);
        screenshot(window, "logged-in-restored");
        QVERIFY(window.host()->addComponent(QStringLiteral("Clock")));
        QTRY_VERIFY(!window.host()->isBusy());
        QPointer<HostShell> old = window.host();
        answer(window, QMessageBox::Cancel);
        window.close();
        QVERIFY(window.isVisible());
        QCOMPARE(window.host(), old.data());
        answer(window, QMessageBox::Discard);
        window.close();
        QTRY_VERIFY(!window.isVisible());
    }
    void invalidHistory()
    {
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.show();
        login(window, "bob", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
        auto *sessions = list(window, "sessionList");
        auto *turns = list(window, "turnList");
        QTRY_COMPARE(sessions->count(), 1);
        sessions->setCurrentRow(0);
        const QByteArray before = window.host()->currentSurfaceJson();
        QPointer<HostShell> shell = window.host();
        action(window, "continueSession")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QCOMPARE(window.host(), shell.data());
        QCOMPARE(window.host()->currentSurfaceJson(), before);
        QVERIFY(!message(window)->text().isEmpty());
        QVERIFY(window.findChild<QLabel *>("sessionState")->text().contains(QStringLiteral("开始对话")));
        action(window, "browseSession")->click();
        QTRY_COMPARE(turns->count(), 1);
        turns->setCurrentRow(0);
        QTRY_VERIFY(window.findChild<QWidget *>("historyPreview")->isVisible());
        QTest::qWait(500);
        QVERIFY(!action(window, "applyHistory")->isEnabled());
        QCOMPARE(window.host()->currentSurfaceJson(), before);
        action(window, "closePreview")->click();
        answer(window, QMessageBox::Yes);
        action(window, "deleteSession")->click();
        QTRY_COMPARE(sessions->count(), 0);
        action(window, "workspaceLogout")->click();
        QTRY_VERIFY(action(window, "workspaceLogin")->isVisible());
    }

    void concurrentWorkspaces()
    {
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        std::vector<std::unique_ptr<WorkspaceWindow>> windows;
        for (int index = 0; index < 6; ++index) {
            std::unique_ptr<WorkspaceWindow> window(new WorkspaceWindow(catalog));
            QVERIFY(window->initialize());
            window->resize(900, 700);
            window->show();
            login(*window, index % 2 ? "alice" : "bob", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
            QTRY_VERIFY(action(*window, "saveLayout")->isVisible());
            windows.push_back(std::move(window));
        }
        for (int round = 0; round < 2; ++round) {
            for (auto &window : windows) {
                window->host()->promptInput()->setText(QStringLiteral("并发编排"));
                window->host()->composeButton()->click();
            }
            QPointer<Calculator> calculator = windows.front()->host()->findChild<Calculator *>();
            QVERIFY(calculator);
            calculator->setInputText(QStringLiteral("6×7"));
            calculator->pressButton(QStringLiteral("="));
            QTRY_COMPARE(calculator->statusText(), QStringLiteral("已持久化"));
            QCOMPARE(calculator->inputText(), QStringLiteral("42"));
            int success = 0;
            int overloaded = 0;
            for (auto &window : windows) {
                QTRY_VERIFY(!window->host()->isBusy());
                if (window->host()->progressLabel()->text() == QStringLiteral("编排成功")) {
                    ++success;
                    QTRY_VERIFY(message(*window)->text().contains(QStringLiteral("布局已保存")));
                } else if (window->host()->statusPanel()->toPlainText().contains(QStringLiteral("composition_overloaded"))) {
                    ++overloaded;
                }
            }
            QCOMPARE(success, 4);
            QCOMPARE(overloaded, 2);
        }
        for (auto &window : windows) {
            QPointer<HostShell> old = window->host();
            action(*window, "newSession")->click();
            QTRY_VERIFY(old.isNull());
            action(*window, "workspaceLogout")->click();
            QTRY_VERIFY(action(*window, "workspaceLogin")->isVisible());
        }
        windows.clear();
        QTest::qWait(1200);
    }

    void expiryWhileComposing()
    {
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "bob", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
        QPointer<HostShell> old = window.host();
        window.host()->promptInput()->setText(QStringLiteral("慢响应"));
        window.host()->composeButton()->click();
        QTRY_VERIFY(old && old->isBusy());
        QTRY_VERIFY(old.isNull());
        QTRY_VERIFY(action(window, "workspaceLogin")->isVisible());
        QVERIFY(!action(window, "saveLayout")->isVisible());
        const QByteArray guest = window.host()->currentSurfaceJson();
        QTest::qWait(3500);
        QCOMPARE(window.host()->currentSurfaceJson(), guest);
        QVERIFY(window.host()->promptInput()->text().isEmpty());
        QCOMPARE(list(window, "sessionList")->count(), 0);
    }

    void loginDialogFailure()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        const QString password = qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD");
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "alice", password + QStringLiteral("-wrong"));
        QPointer<QDialog> dialog(window.findChild<QDialog *>(QStringLiteral("accountDialog")));
        QVERIFY(dialog);
        QLabel *feedback = dialog->findChild<QLabel *>(QStringLiteral("loginFeedback"));
        QVERIFY(feedback);
        QTRY_VERIFY(feedback->isVisible() && feedback->text().contains(QStringLiteral("账号或密码错误")));
        QVERIFY(dialog && dialog->isVisible());
        QVERIFY(!action(window, "saveLayout")->isVisible());
        screenshot(*dialog, "login-failure");
        dialog->findChild<QLineEdit *>(QStringLiteral("loginPassword"))->setText(password);
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
        QVERIFY(dialog.isNull() || !dialog->isVisible());
        action(window, "workspaceLogout")->click();
        QTRY_VERIFY(action(window, "workspaceLogin")->isVisible());
        window.close();
    }

    void loginFailureStaysInDialog()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        ComponentCatalog catalog;
        QVERIFY(configureFor(&catalog, server.baseUrl()));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "missing-user", "wrong-password-1");
        QPointer<QDialog> dialog(window.findChild<QDialog *>(QStringLiteral("accountDialog")));
        QVERIFY(dialog);
        QTRY_COMPARE(server.count("POST /api/auth/login "), 1);
        QVERIFY(server.reply(lastRequestIndex(server, "POST /api/auth/login "),
            QJsonDocument(QJsonObject{{"error", QJsonObject{{"code", "login_failed"},
                                                           {"message", "账号或密码错误"}}}}).toJson(),
            "401 Unauthorized"));
        QLabel *feedback = dialog->findChild<QLabel *>(QStringLiteral("loginFeedback"));
        QVERIFY(feedback);
        QTRY_VERIFY(feedback->isVisible() && feedback->text().contains(QStringLiteral("账号或密码错误")));
        QVERIFY(dialog && dialog->isVisible());
        QVERIFY(!message(window)->text().contains(QStringLiteral("账号或密码错误")));
        QVERIFY(dialog->findChild<QLineEdit *>(QStringLiteral("loginUsername"))->isEnabled());
        QVERIFY(dialog->findChild<QLineEdit *>(QStringLiteral("loginPassword"))->isEnabled());
        QDialogButtonBox *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(buttons && buttons->button(QDialogButtonBox::Ok)->isEnabled());

        dialog->findChild<QLineEdit *>(QStringLiteral("loginUsername"))->setText(QStringLiteral("alice"));
        dialog->findChild<QLineEdit *>(QStringLiteral("loginPassword"))->setText(QStringLiteral("wrong-password-2"));
        buttons->button(QDialogButtonBox::Ok)->click();
        QTRY_COMPARE(server.count("POST /api/auth/login "), 2);
        QVERIFY(server.reply(lastRequestIndex(server, "POST /api/auth/login "),
            QJsonDocument(QJsonObject{{"error", QJsonObject{{"code", "login_failed"},
                                                           {"message", "账号或密码错误"}}}}).toJson(),
            "401 Unauthorized"));
        QTRY_VERIFY(feedback->isVisible() && feedback->text().contains(QStringLiteral("账号或密码错误")));
        QVERIFY(dialog && dialog->isVisible());
        QTRY_VERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());

        dialog->findChild<QLineEdit *>(QStringLiteral("loginPassword"))->clear();
        buttons->button(QDialogButtonBox::Ok)->click();
        QTRY_VERIFY(feedback->text().contains(QStringLiteral("请输入账号和密码")));
        QCOMPARE(server.count("POST /api/auth/login "), 2);
        QVERIFY(dialog && dialog->isVisible());

        dialog->findChild<QLineEdit *>(QStringLiteral("loginPassword"))->setText(QStringLiteral("correct-password"));
        buttons->button(QDialogButtonBox::Ok)->click();
        QTRY_COMPARE(server.count("POST /api/auth/login "), 3);
        QTRY_VERIFY(feedback->text().contains(QStringLiteral("正在登录")));
        QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
        QVERIFY(!dialog->findChild<QLineEdit *>(QStringLiteral("loginUsername"))->isEnabled());
        QPushButton *cancelButton = buttons->button(QDialogButtonBox::Cancel);
        QVERIFY(cancelButton && cancelButton->isEnabled());
        cancelButton->click();
        QTRY_VERIFY(dialog.isNull() || !dialog->isVisible());
        QTRY_VERIFY(action(window, "workspaceLogin")->isEnabled());
        QVERIFY(!action(window, "saveLayout")->isVisible());
        server.reply(lastRequestIndex(server, "POST /api/auth/login "),
                     loginResponse("token-cancelled"));
        QTest::qWait(100);
        QVERIFY(!action(window, "saveLayout")->isVisible());

        login(window, "alice", QStringLiteral("correct-password"));
        QTRY_COMPARE(server.count("POST /api/auth/login "), 4);
        QVERIFY(server.reply(lastRequestIndex(server, "POST /api/auth/login "),
                             loginResponse("token-final")));
        QTRY_VERIFY(action(window, "saveLayout")->isVisible());
    }

    void favoritePreviewLateResponseKeepsLatestSelection()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        ComponentCatalog catalog;
        QVERIFY(configureFor(&catalog, server.baseUrl()));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "preview-user", "password-123");
        QTRY_COMPARE(server.count("POST /api/auth/login "), 1);
        QVERIFY(server.reply(server.index("POST /api/auth/login "), loginResponse("preview-token")));
        QTRY_VERIFY(server.index("GET /api/sessions", "?q=") >= 0);
        QTRY_VERIFY(server.index("GET /api/favorites", "?q=") >= 0);
        QVERIFY(server.reply(server.index("GET /api/sessions", "?q="),
                             QJsonDocument(QJsonObject{{"sessions", QJsonArray()}}).toJson()));
        const QString idA = QStringLiteral("11111111-1111-1111-1111-111111111111");
        const QString idB = QStringLiteral("22222222-2222-2222-2222-222222222222");
        const QJsonArray favorites{
            QJsonObject{{"id", idA}, {"name", "收藏 A"}, {"createdAt", "2026-01-01T00:00:00.000Z"}},
            QJsonObject{{"id", idB}, {"name", "收藏 B"}, {"createdAt", "2026-01-01T00:00:00.000Z"}}};
        QVERIFY(server.reply(server.index("GET /api/favorites", "?q="),
                             QJsonDocument(QJsonObject{{"favorites", favorites}}).toJson()));
        auto *list = window.findChild<QListWidget *>(QStringLiteral("favoriteList"));
        QVERIFY(list);
        QTRY_COMPARE(list->count(), 2);
        QWidget *preview = window.findChild<QWidget *>(QStringLiteral("historyPreview"));
        QVERIFY(preview);
        const QJsonObject surfaceA{{"version", "0.1"}, {"surfaceId", "main"}, {"root", "clock-a"},
            {"nodes", QJsonArray{QJsonObject{{"id", "clock-a"}, {"type", "Clock"}}}}};
        const QJsonObject surfaceB{{"version", "0.1"}, {"surfaceId", "main"}, {"root", "clock-b"},
            {"nodes", QJsonArray{QJsonObject{{"id", "clock-b"}, {"type", "Clock"}}}}};
        list->setCurrentItem(favoriteItem(list, QStringLiteral("收藏 A")));
        QTRY_VERIFY(server.index("GET /api/favorites/", idA.toUtf8()) >= 0);
        QTRY_VERIFY(preview->isVisible());
        QVERIFY(!action(window, "applyHistory")->isEnabled());
        QLabel *loading = preview->findChild<QLabel *>(QStringLiteral("previewMessage"));
        QVERIFY(loading && loading->text().contains(QStringLiteral("正在加载")));
        list->setCurrentItem(favoriteItem(list, QStringLiteral("收藏 B")));
        QTRY_VERIFY(server.index("GET /api/favorites/", idB.toUtf8()) >= 0);
        const QJsonObject bodyB{{"id", idB}, {"name", "收藏 B"},
            {"createdAt", "2026-01-01T00:00:00.000Z"}, {"surface", surfaceB}};
        QVERIFY(server.reply(server.index("GET /api/favorites/", idB.toUtf8()),
                             QJsonDocument(bodyB).toJson()));
        QTRY_COMPARE(server.count("POST /surface/import "), 1);
        QVERIFY(server.reply(server.index("POST /surface/import "),
                             QJsonDocument(QJsonObject{{"surface", surfaceB}}).toJson()));
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        QLabel *source = preview->findChild<QLabel *>(QStringLiteral("previewSource"));
        QVERIFY(source && source->text().contains(QStringLiteral("收藏 B")));
        const QJsonObject bodyA{{"id", idA}, {"name", "收藏 A"},
            {"createdAt", "2026-01-01T00:00:00.000Z"}, {"surface", surfaceA}};
        QVERIFY(server.reply(server.index("GET /api/favorites/", idA.toUtf8()),
                             QJsonDocument(bodyA).toJson()));
        QTest::qWait(150);
        QCOMPARE(server.count("POST /surface/import "), 1);
        QVERIFY(source->text().contains(QStringLiteral("收藏 B")));
        QVERIFY(action(window, "applyHistory")->isEnabled());
    }

    void cancelComposition()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        HostShell *host = window.host();
        QVERIFY(host);
        QVERIFY(!host->cancelComposeButton()->isVisible());
        const QByteArray before = host->currentSurfaceJson();
        host->promptInput()->setText(QStringLiteral("慢响应"));
        host->composeButton()->click();
        QTRY_VERIFY(host->isBusy());
        QTRY_VERIFY(host->cancelComposeButton()->isVisible());
        QTest::qWait(400);
        screenshot(window, "composition-running");
        host->cancelComposeButton()->click();
        QTRY_VERIFY(!host->isBusy());
        QCOMPARE(host->progressLabel()->text(), QStringLiteral("已终止编排"));
        QCOMPARE(host->currentSurfaceJson(), before);
        screenshot(window, "composition-cancelled");
        QTest::qWait(300);
        host->promptInput()->setText(QStringLiteral("正常编排"));
        host->composeButton()->click();
        QTRY_VERIFY(!host->isBusy());
        QTRY_COMPARE(host->progressLabel()->text(), QStringLiteral("编排成功"));
        window.close();
    }

    void favoritesLifecycle()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        const QString password = qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD");
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        QTest::qWait(120);
        QVERIFY(!action(window, "favoriteLayout")->isVisible());
        login(window, "alice", password);
        QTRY_VERIFY(action(window, "favoriteLayout")->isVisible());
        auto *favorites = list(window, "favoriteList");
        auto *sessions = list(window, "sessionList");
        auto *turns = list(window, "turnList");
        auto *favoriteName = window.findChild<QLineEdit *>("favoriteName");
        QVERIFY(favorites && sessions && turns && favoriteName);
        QTRY_VERIFY(sessions->count() > 0);
        const int sessionsBefore = sessions->count();
        const int favoritesBefore = favorites->count();
        favoriteName->setText(QStringLiteral("无会话起始布局"));
        action(window, "favoriteLayout")->click();
        QTRY_VERIFY(message(window)->text().contains(QStringLiteral("已收藏")));
        QTRY_COMPARE(favorites->count(), favoritesBefore + 1);
        QCOMPARE(sessions->count(), sessionsBefore);
        QCOMPARE(turns->count(), 0);
        QVERIFY(window.host()->applySurface(longFavoriteSurface()).applied);
        QTest::qWait(100);
        favoriteName->setText(longFavoriteName());
        action(window, "favoriteLayout")->click();
        QTRY_COMPARE(favorites->count(), favoritesBefore + 2);
        QCOMPARE(sessions->count(), sessionsBefore);
        QVERIFY(window.host()->applySurface(fixture(QStringLiteral(
            "shared/fixtures/surface-spec/valid/duplicate-calculators.json"))).applied);
        QTest::qWait(100);
        action(window, "saveLayout")->click();
        QTRY_COMPARE(sessions->count(), sessionsBefore + 1);
        QTRY_COMPARE(turns->count(), 1);
        QTRY_VERIFY(action(window, "saveLayout")->isEnabled());
        favoriteName->setText(QStringLiteral("我的双计算器"));
        action(window, "favoriteLayout")->click();
        QTRY_VERIFY(message(window)->text().contains(QStringLiteral("已收藏")));
        QTRY_COMPARE(favorites->count(), favoritesBefore + 3);
        QCOMPARE(sessions->count(), sessionsBefore + 1);
        QCOMPARE(turns->count(), 1);
        favoriteName->clear();
        action(window, "favoriteLayout")->click();
        QTRY_COMPARE(favorites->count(), favoritesBefore + 4);
        favoriteName->setText(QStringLiteral("待删除收藏"));
        action(window, "favoriteLayout")->click();
        QTRY_COMPARE(favorites->count(), favoritesBefore + 5);

        QWidget *preview = window.findChild<QWidget *>("historyPreview");
        QVERIFY(preview);
        QListWidgetItem *same = favoriteItem(favorites, QStringLiteral("我的双计算器"));
        QVERIFY(same);
        favorites->setCurrentItem(same);
        QTRY_VERIFY(preview->isVisible());
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        action(window, "applyHistory")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QTRY_VERIFY(window.host()->surfaceMetadata()->text().contains(QStringLiteral("来源：收藏")));
        QCOMPARE(turns->count(), 1);
        QCOMPARE(sessions->count(), sessionsBefore + 1);
        action(window, "closePreview")->click();

        turns->setCurrentRow(0);
        QTRY_VERIFY(preview->isVisible());
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        QLabel *title = preview->findChild<QLabel *>("previewTitle");
        QLabel *source = preview->findChild<QLabel *>("previewSource");
        QPushButton *close = action(window, "closePreview");
        QPushButton *apply = action(window, "applyHistory");
        QVERIFY(title && source && close && apply);
        QVERIFY(title->text().contains(QStringLiteral("历史预览")));
        QVERIFY(source->toolTip().contains(QStringLiteral("会话")));
        QVERIFY(source->text().contains(QStringLiteral("第 1 轮")));
        const QRect titleRect(title->mapTo(preview, QPoint()), title->size());
        const QRect closeRect(close->mapTo(preview, QPoint()), close->size());
        QVERIFY(!titleRect.intersects(closeRect));
        QVERIFY(source->mapTo(preview, QPoint()).y() > titleRect.bottom());
        QVERIFY(!previewHasRealWidgets(preview));
        const QSet<QString> cardTexts = previewCardTexts(preview);
        QVERIFY(cardTexts.contains(QStringLiteral("计算器 · 1")));
        QVERIFY(cardTexts.contains(QStringLiteral("计算器 · 2")));
        for (QWidget *card : preview->findChildren<QWidget *>(QStringLiteral("previewCard"))) {
            QVERIFY(!qobject_cast<QPushButton *>(card));
            QVERIFY(card->toolTip().contains(QStringLiteral("calculator-left"))
                    || card->toolTip().contains(QStringLiteral("calculator-right")));
            QLabel *icon = card->findChild<QLabel *>(QStringLiteral("previewCardIcon"));
            QVERIFY(icon && icon->pixmap() && !icon->pixmap()->isNull());
        }
        QVERIFY(apply->isVisible());
        QVERIFY(preview->rect().contains(QRect(apply->mapTo(preview, QPoint()), apply->size())));
        screenshot(window, "history-preview");
        const QByteArray beforeClose = window.host()->currentSurfaceJson();
        action(window, "closePreview")->click();
        QTRY_VERIFY(!preview->isVisible());
        QCOMPARE(window.host()->currentSurfaceJson(), beforeClose);
        QCOMPARE(sessions->count(), sessionsBefore + 1);

        QListWidgetItem *active = nullptr;
        for (int index = 0; index < sessions->count(); ++index)
            if (sessions->item(index)->text().startsWith(QStringLiteral("▌")))
                active = sessions->item(index);
        QVERIFY(active);
        sessions->setCurrentItem(active);
        answer(window, QMessageBox::Yes);
        action(window, "deleteSession")->click();
        QTRY_COMPARE(sessions->count(), sessionsBefore);
        QTRY_COMPARE(turns->count(), 0);
        QTRY_VERIFY(favoriteItem(favorites, QStringLiteral("我的双计算器")));

        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("我的双计算器")));
        QTRY_VERIFY(preview->isVisible());
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        QVERIFY(title->text().contains(QStringLiteral("收藏预览")));
        QVERIFY(source->text().contains(QStringLiteral("我的双计算器")));
        QCOMPARE(preview->findChildren<QWidget *>(QStringLiteral("previewCard")).size(), 2);
        screenshot(window, "favorite-preview");
        action(window, "applyHistory")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QTRY_VERIFY(window.host()->surfaceMetadata()->text().contains(QStringLiteral("来源：收藏")));
        QVERIFY(window.host()->currentSurfaceJson().contains("calculator-left"));
        QCOMPARE(sessions->count(), sessionsBefore);
        QCOMPARE(turns->count(), 0);
        QVERIFY(window.findChild<QLabel *>("sessionState")->text().contains(QStringLiteral("开始对话")));

        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("无会话起始布局")));
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        const QByteArray applied = window.host()->currentSurfaceJson();
        action(window, "closePreview")->click();
        QCOMPARE(window.host()->currentSurfaceJson(), applied);
        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("待删除收藏")));
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        const int beforeDelete = favorites->count();
        const QByteArray layoutBeforeDelete = window.host()->currentSurfaceJson();
        answer(window, QMessageBox::No);
        action(window, "deleteFavorite")->click();
        QTest::qWait(100);
        QCOMPARE(favorites->count(), beforeDelete);
        answer(window, QMessageBox::Yes);
        action(window, "deleteFavorite")->click();
        QTRY_COMPARE(favorites->count(), beforeDelete - 1);
        QVERIFY(!favoriteItem(favorites, QStringLiteral("待删除收藏")));
        QCOMPARE(window.host()->currentSurfaceJson(), layoutBeforeDelete);
        QCOMPARE(sessions->count(), sessionsBefore);
        window.close();
    }

    void favoritesRecovery()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        QTest::qWait(120);
        QVERIFY(!action(window, "favoriteLayout")->isVisible());
        login(window, "alice", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
        QTRY_VERIFY(action(window, "favoriteLayout")->isVisible());
        auto *favorites = list(window, "favoriteList");
        auto *sessions = list(window, "sessionList");
        QVERIFY(favorites && sessions);
        QTRY_VERIFY(sessions->count() > 0);
        QTRY_COMPARE(favorites->count(), 4);
        QVERIFY(favoriteItem(favorites, QStringLiteral("无会话起始布局")));
        QVERIFY(favoriteItem(favorites, QStringLiteral("我的双计算器")));
        QVERIFY(favoriteItem(favorites, longFavoriteName()));
        QVERIFY(!favoriteItem(favorites, QStringLiteral("待删除收藏")));
        bool defaultNamed = false;
        bool timeShown = false;
        for (int index = 0; index < favorites->count(); ++index) {
            QListWidgetItem *item = favorites->item(index);
            const QString name = item->data(Qt::UserRole + 1).toString();
            QVERIFY(item->toolTip().contains(QStringLiteral("ID：")));
            if (name.startsWith(QStringLiteral("收藏 "))) {
                defaultNamed = true;
                if (item->text().contains(name)
                    && QRegularExpression(QStringLiteral("\\d{2}-\\d{2} \\d{2}:\\d{2}"))
                           .match(item->text()).hasMatch())
                    timeShown = true;
            }
        }
        QVERIFY(defaultNamed);
        QVERIFY(timeShown);

        QWidget *preview = window.findChild<QWidget *>("historyPreview");
        QVERIFY(preview);
        QScrollArea *previewScroll = preview->findChild<QScrollArea *>();
        QLabel *title = preview->findChild<QLabel *>("previewTitle");
        QLabel *source = preview->findChild<QLabel *>("previewSource");
        QPushButton *close = action(window, "closePreview");
        QPushButton *apply = action(window, "applyHistory");
        QVERIFY(previewScroll && title && source && close && apply);

        favorites->setCurrentItem(favoriteItem(favorites, longFavoriteName()));
        QTRY_VERIFY(preview->isVisible());
        QTRY_VERIFY(apply->isEnabled());
        QVERIFY(source->toolTip().contains(longFavoriteName()));
        QVERIFY(source->text().size() < source->toolTip().size());
        QTRY_VERIFY(previewScroll->verticalScrollBar()->maximum() > 0);
        action(window, "closePreview")->click();

        const int sessionsBefore = sessions->count();
        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("我的双计算器")));
        QTRY_VERIFY(preview->isVisible());
        QTRY_VERIFY(apply->isEnabled());
        QVERIFY(title->text().contains(QStringLiteral("收藏预览")));
        QVERIFY(source->text().contains(QStringLiteral("我的双计算器")));
        QVERIFY(!previewHasRealWidgets(preview));
        QCOMPARE(preview->findChildren<QWidget *>(QStringLiteral("previewCard")).size(), 2);
        const QSet<QString> texts = previewCardTexts(preview);
        QVERIFY(texts.contains(QStringLiteral("计算器 · 1")));
        QVERIFY(texts.contains(QStringLiteral("计算器 · 2")));
        for (QWidget *card : preview->findChildren<QWidget *>(QStringLiteral("previewCard")))
            QVERIFY(card->toolTip().startsWith(QStringLiteral("组件 ID：")));
        QVERIFY(!QRect(title->mapTo(preview, QPoint()), title->size())
                     .intersects(QRect(close->mapTo(preview, QPoint()), close->size())));
        QVERIFY(source->mapTo(preview, QPoint()).y() > title->mapTo(preview, QPoint()).y());
        QVERIFY(preview->rect().contains(QRect(apply->mapTo(preview, QPoint()), apply->size())));
        screenshot(window, "favorite-preview");
        const QByteArray beforeClose = window.host()->currentSurfaceJson();
        action(window, "closePreview")->click();
        QCOMPARE(window.host()->currentSurfaceJson(), beforeClose);

        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("我的双计算器")));
        QTRY_VERIFY(apply->isEnabled());
        action(window, "applyHistory")->click();
        QTRY_VERIFY(!window.host()->isBusy());
        QTRY_VERIFY(window.host()->surfaceMetadata()->text().contains(QStringLiteral("来源：收藏")));
        QTRY_VERIFY(window.host()->progressLabel()->text().contains(QStringLiteral("收藏")));
        QCOMPARE(sessions->count(), sessionsBefore);
        QVERIFY(window.findChild<QLabel *>("sessionState")->text().contains(QStringLiteral("开始对话")));

        action(window, "closePreview")->click();
        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("无会话起始布局")));
        QTRY_VERIFY(apply->isEnabled());
        QCOMPARE(preview->findChildren<QWidget *>(QStringLiteral("previewCard")).size(), 8);
        QApplication::setActiveWindow(&window);
        close->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(close->hasFocus());
        QTest::keyClick(close, Qt::Key_Space);
        QTRY_VERIFY(!preview->isVisible());
        window.close();
    }

    void invalidFavorite()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "alice", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
        auto *favorites = list(window, "favoriteList");
        QVERIFY(favorites);
        QTRY_VERIFY(favoriteItem(favorites, QStringLiteral("失效收藏")));
        QWidget *preview = window.findChild<QWidget *>("historyPreview");
        QVERIFY(preview);
        const QByteArray before = window.host()->currentSurfaceJson();
        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("失效收藏")));
        QTRY_VERIFY(preview->isVisible());
        QLabel *failure = nullptr;
        QTRY_VERIFY((failure = preview->findChild<QLabel *>(QStringLiteral("previewMessage")))
                    && !failure->text().contains(QStringLiteral("正在加载")));
        QVERIFY(!failure->text().isEmpty());
        QVERIFY(!action(window, "applyHistory")->isEnabled());
        QCOMPARE(window.host()->currentSurfaceJson(), before);
        const int countBefore = favorites->count();
        answer(window, QMessageBox::Yes);
        action(window, "deleteFavorite")->click();
        QTRY_COMPARE(favorites->count(), countBefore - 1);
        QVERIFY(!favoriteItem(favorites, QStringLiteral("失效收藏")));
        QCOMPARE(window.host()->currentSurfaceJson(), before);
        window.close();
    }

    void presentationScales()
    {
        QVERIFY2(qEnvironmentVariableIsSet("A2UI_WORKSPACE_TEST_URL"), "run with the controlled Backend script");
        ComponentCatalog catalog;
        QVERIFY(configure(&catalog));
        WorkspaceWindow window(catalog);
        QVERIFY(window.initialize());
        window.resize(900, 700);
        window.show();
        login(window, "alice", qEnvironmentVariable("A2UI_WORKSPACE_TEST_PASSWORD"));
        QTRY_VERIFY(action(window, "favoriteLayout")->isVisible());
        auto *sessions = list(window, "sessionList");
        auto *turns = list(window, "turnList");
        QTRY_VERIFY(sessions->count() > 0);
        QVERIFY(window.host()->applySurface(fixture(QStringLiteral(
            "shared/layout-presets/monitoring.json"))).applied);
        QWidget *overview = nodeWidget(window.host()->surfaceHost(), QStringLiteral("overview"));
        QWidget *pointList = nodeWidget(window.host()->surfaceHost(), QStringLiteral("point-list"));
        QVERIFY(overview && pointList);
        QTRY_VERIFY(overview->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(
            QStringLiteral("当前环境")));
        QPushButton *selectB = nullptr;
        for (QPushButton *button : pointList->findChildren<QPushButton *>(QStringLiteral("pointSelect")))
            if (button->property("pointId").toString() == QStringLiteral("b")) selectB = button;
        QVERIFY(selectB);
        selectB->click();
        QTRY_VERIFY(overview->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(
            QStringLiteral("B")));
        QWidget *trend = nodeWidget(window.host()->surfaceHost(), QStringLiteral("trend"));
        QVERIFY(trend);
        QComboBox *metric = trend->findChild<QComboBox *>(QStringLiteral("trendMetric"));
        QVERIFY(metric);
        metric->setCurrentIndex(1);
        screenshot(window, "monitoring");
        QTRY_VERIFY(window.host()->layoutEditButton()->isEnabled());
        window.host()->layoutEditButton()->click();
        QTRY_VERIFY(window.host()->isLayoutEditing());
        QTest::qWait(120);
        QVERIFY(!window.host()->surfaceHost()->findChildren<QWidget *>(QStringLiteral("layoutEditHandle")).isEmpty());
        screenshot(window, "layout-editing");
        window.host()->layoutEditButton()->click();
        QTRY_VERIFY(!window.host()->isLayoutEditing());

        sessions->setCurrentRow(0);
        action(window, "browseSession")->click();
        QTRY_VERIFY(turns->count() > 0);
        turns->setCurrentRow(0);
        QWidget *preview = window.findChild<QWidget *>("historyPreview");
        QTRY_VERIFY(preview->isVisible());
        QTRY_VERIFY(action(window, "applyHistory")->isEnabled());
        QScrollArea *previewScroll = preview->findChild<QScrollArea *>();
        QLabel *title = preview->findChild<QLabel *>("previewTitle");
        QLabel *source = preview->findChild<QLabel *>("previewSource");
        QPushButton *close = action(window, "closePreview");
        QPushButton *apply = action(window, "applyHistory");
        QVERIFY(previewScroll && title && source && close && apply);
        QVERIFY(!window.host()->surfaceScrollArea()->viewport()->rect().isEmpty());
        QVERIFY(!QRect(title->mapTo(preview, QPoint()), title->size())
                     .intersects(QRect(close->mapTo(preview, QPoint()), close->size())));
        QVERIFY(source->mapTo(preview, QPoint()).y() > title->mapTo(preview, QPoint()).y());
        QVERIFY(apply->mapTo(preview, QPoint()).y() >= previewScroll->mapTo(preview, QPoint()).y());
        QVERIFY(preview->rect().contains(QRect(apply->mapTo(preview, QPoint()), apply->size())));
        QVERIFY(preview->rect().contains(QRect(close->mapTo(preview, QPoint()), close->size())));
        QVERIFY(window.host()->surfaceScrollArea() != previewScroll);
        screenshot(window, "history-preview");
        action(window, "closePreview")->click();

        auto *favorites = list(window, "favoriteList");
        favorites->setCurrentItem(favoriteItem(favorites, QStringLiteral("我的双计算器")));
        QTRY_VERIFY(apply->isEnabled());
        QTRY_VERIFY(source->text().contains(QStringLiteral("我的双计算器")));
        screenshot(window, "favorite-preview");
        favorites->setCurrentItem(favoriteItem(favorites, longFavoriteName()));
        QTRY_VERIFY(apply->isEnabled());
        QTRY_VERIFY(source->text() != source->toolTip());
        QVERIFY(source->toolTip().contains(longFavoriteName()));
        QTRY_VERIFY(previewScroll->verticalScrollBar()->maximum() > 0);
        screenshot(window, "favorite-preview-scroll");
        action(window, "closePreview")->click();
        window.close();
    }


};

QTEST_MAIN(WorkspaceWindowTest)
#include "test_workspace_window.moc"
