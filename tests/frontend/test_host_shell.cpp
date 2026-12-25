#include "HostShell.h"
#include "SurfaceRenderer.h"
#include "Theme.h"
#include "WidgetRegistry.h"
#include "ControlledHttpServer.h"

#include <QApplication>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QVariant>
#include <QVBoxLayout>
#include <QtTest>

namespace {

QByteArray hostHttpResponse(int status, const QByteArray &body)
{
    return QByteArrayLiteral("HTTP/1.1 ") + QByteArray::number(status)
        + (status == 200 ? QByteArrayLiteral(" OK\r\n")
                         : QByteArrayLiteral(" Unprocessable Entity\r\n"))
        + QByteArrayLiteral("Content-Type: application/json\r\nConnection: close\r\nContent-Length: ")
        + QByteArray::number(body.size()) + QByteArrayLiteral("\r\n\r\n") + body;
}

void hostReplyOnce(QTcpServer *server, const QByteArray &body, int status)
{
    QObject::connect(server, &QTcpServer::newConnection, server, [server, body, status]() {
        QTcpSocket *socket = server->nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, body, status]() {
            const QByteArray request = socket->readAll();
            if (!request.contains("\r\n\r\n")) {
                return;
            }
            socket->write(hostHttpResponse(status, body));
            socket->disconnectFromHost();
        });
    });
}

void hostReplySequence(QTcpServer *server,
                       const QList<QPair<int, QByteArray> > &responses,
                       int *nextResponse)
{
    QObject::connect(server, &QTcpServer::newConnection, server,
                     [server, responses, nextResponse]() {
        QTcpSocket *socket = server->nextPendingConnection();
        const int index = *nextResponse;
        ++(*nextResponse);
        const QPair<int, QByteArray> response = responses.at(index);
        QObject::connect(socket, &QTcpSocket::readyRead, socket,
                         [socket, response]() {
            const QByteArray request = socket->readAll();
            if (!request.contains("\r\n\r\n")) {
                return;
            }
            socket->write(hostHttpResponse(response.first, response.second));
            socket->disconnectFromHost();
        });
    });
}

int lastRequestIndex(ControlledHttpServer &server, const QByteArray &prefix)
{
    for (int index = server.requests.size() - 1; index >= 0; --index)
        if (server.requests.at(index).bytes.startsWith(prefix)) return index;
    return -1;
}

} // namespace

class HostShellTest : public QObject
{
    Q_OBJECT

private slots:
    void exposesFixedControlsAndScrollableMainSurface()
    {
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            QWidget *widget = new QWidget(parent);
            widget->setMinimumSize(1000, 800);
            return widget;
        }));

        a2ui::HostShell shell(registry);
        QVERIFY(shell.promptInput());
        QVERIFY(shell.composeButton());
        QVERIFY(shell.progressLabel());
        QVERIFY(shell.statusPanel());
        QVERIFY(shell.statusPanel()->isReadOnly());
        QVERIFY(shell.statusSummary());
        QVERIFY(shell.diagnosticsToggle());
        QVERIFY(shell.importButton());
        QVERIFY(shell.exportButton());
        QVERIFY(shell.restoreDefaultButton());
        QVERIFY(shell.workspaceSplitter());
        QCOMPARE(shell.workspaceSplitter()->count(), 2);
        QVERIFY(shell.statusPanel()->isHidden());
        QVERIFY(shell.findChild<QWidget *>(QStringLiteral("workspaceControlPane")));
        QVERIFY(shell.findChild<QWidget *>(QStringLiteral("surfaceStage")));
        QVERIFY(shell.surfaceScrollArea()->widgetResizable());
        QCOMPARE(shell.surfaceScrollArea()->widget(), shell.surfaceHost());

        const QByteArray surface = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[\"clock-main\"]},"
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(surface).applied);

        shell.resize(360, 280);
        shell.show();
        QCoreApplication::processEvents();
        QVERIFY(shell.surfaceScrollArea()->horizontalScrollBar()->maximum() > 0);
        QVERIFY(shell.surfaceScrollArea()->verticalScrollBar()->maximum() > 0);
        QCOMPARE(shell.progressLabel()->property("statusKind").toString(),
                 QStringLiteral("success"));
        QVERIFY(shell.exportButton()->isEnabled());
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("main")));
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("2 个节点")));
    }

    void lateLayoutRepliesCannotOverwriteNewSuccessOrExportTarget()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        qApp->setProperty("a2ui.compositionApiTimeoutMs", 3000);
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory("Clock", [](QWidget *parent) { return new QWidget(parent); }));
        a2ui::HostShell shell(registry);
        const QByteArray first = R"({"version":"0.1","surfaceId":"main","root":"clock","nodes":[{"id":"clock","type":"Clock"}]})";
        const QByteArray empty = R"({"version":"0.1","surfaceId":"main","root":"empty","nodes":[{"id":"empty","type":"Column","children":[]}]})";
        QVERIFY(shell.applySurface(first).applied);
        QVERIFY(shell.importSurfaceDocument(first));
        QTRY_COMPARE(server.count("POST "), 1);
        QVERIFY(!shell.composeButton()->isEnabled());
        QVERIFY(shell.applySurface(empty).applied);
        const QByteArray latest = shell.currentSurfaceJson();
        QCOMPARE(shell.progressLabel()->text(), QStringLiteral("界面已就绪"));
        QVERIFY(!shell.exportButton()->isEnabled());
        QVERIFY(!shell.exportCurrentSurface(QStringLiteral("/tmp/should-not-write-a2ui.json")));
        QVERIFY(server.reply(0, QByteArrayLiteral("{\"surface\":") + first + "}"));
        QTRY_VERIFY(shell.composeButton()->isEnabled());
        QCOMPARE(shell.currentSurfaceJson(), latest);
        QCOMPARE(shell.progressLabel()->text(), QStringLiteral("界面已就绪"));
        QVERIFY(shell.statusPanel()->toPlainText().contains("stale_layout"));
        shell.promptInput()->setText("调整");
        shell.composeButton()->click();
        QTRY_COMPARE(server.count("POST "), 2);
        QVERIFY(shell.applySurface(first).applied);
        const QByteArray newer = shell.currentSurfaceJson();
        QVERIFY(server.reply(1, QByteArrayLiteral("{\"surface\":") + empty + "}"));
        QTRY_VERIFY(shell.composeButton()->isEnabled());
        QCOMPARE(shell.currentSurfaceJson(), newer);
        QCOMPARE(shell.progressLabel()->text(), QStringLiteral("界面已就绪"));
    }

    void timeoutAndClosedWorkspaceCannotApplyLateCandidates()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        const QVariant previousTimeout = qApp->property("a2ui.compositionApiTimeoutMs");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        qApp->setProperty("a2ui.compositionApiTimeoutMs", 600);
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory("Clock", [](QWidget *parent) { return new QWidget(parent); }));
        QVERIFY(registry.registerFactory("Calculator", [](QWidget *) -> QWidget * { return nullptr; }));
        auto *shell = new a2ui::HostShell(registry);
        const QByteArray first = R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Column","children":["clock"]},{"id":"clock","type":"Clock"}]})";
        const QByteArray target = R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Row","children":["clock"]},{"id":"clock","type":"Clock"}]})";
        const QByteArray failedFactory = R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Column","children":["clock","calc"]},{"id":"clock","type":"Clock"},{"id":"calc","type":"Calculator"}]})";
        QVERIFY(shell->applySurface(first).applied);
        const QByteArray before = shell->currentSurfaceJson();
        shell->promptInput()->setText("timeout");
        shell->composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 1);
        QTRY_VERIFY(shell->composeButton()->isEnabled());
        QVERIFY(shell->statusSummary()->text().contains(QStringLiteral("超时")));
        QCOMPARE(shell->currentSurfaceJson(), before);
        QVERIFY(shell->layoutEditButton()->isEnabled() && shell->exportButton()->isEnabled());
        shell->promptInput()->setText("retry");
        shell->composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 2);
        QVERIFY(server.reply(1, "{\"surface\":" + target + "}"));
        QTRY_COMPARE(shell->progressLabel()->text(), QStringLiteral("编排成功"));
        const QByteArray latest = shell->currentSurfaceJson();
        server.reply(0, "{\"surface\":" + first + "}");
        QTest::qWait(50);
        QCOMPARE(shell->currentSurfaceJson(), latest);
        shell->promptInput()->setText("factory failure");
        shell->composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 3);
        QVERIFY(server.reply(2, "{\"surface\":" + failedFactory + "}"));
        QTRY_VERIFY(shell->composeButton()->isEnabled());
        QCOMPARE(shell->currentSurfaceJson(), latest);
        shell->promptInput()->setText("close");
        shell->composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 4);
        delete shell;
        server.reply(3, "{\"surface\":" + first + "}");
        QTest::qWait(50);
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
        qApp->setProperty("a2ui.compositionApiTimeoutMs", previousTimeout);
    }

    void reportsInvalidSurfaceWithoutReplacingTheValidContent()
    {
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            return new QWidget(parent);
        }));
        a2ui::HostShell shell(registry);
        const QByteArray valid = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(valid).applied);
        QWidget *active = shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(active);
        QVERIFY(!shell.applySurface(QByteArrayLiteral("{" )).applied);
        QCOMPARE(shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly), active);
        QCOMPARE(shell.progressLabel()->text(), QStringLiteral("界面无效"));
        QVERIFY(shell.statusSummary()->text().contains(QStringLiteral("保留最后有效")));
        QVERIFY(!shell.statusPanel()->toPlainText().isEmpty());
        QVERIFY(shell.statusPanel()->toPlainText().contains(QStringLiteral("invalid_surface")));
        QVERIFY(shell.statusPanel()->toPlainText().contains(QStringLiteral("原始诊断")));
        QCOMPARE(shell.statusPanel()->blockCount(), 2);
        const auto bands = shell.statusPanel()->extraSelections();
        QCOMPARE(bands.size(), 2);
        QVERIFY(bands.first().format.background() != bands.last().format.background());
        QVERIFY(shell.statusPanel()->toPlainText().startsWith("  #02"));
        shell.diagnosticsToggle()->click();
        QVERIFY(!shell.statusPanel()->isHidden());
        shell.diagnosticsToggle()->click();
        QVERIFY(shell.statusPanel()->isHidden());
    }

    void diagnosticHistoryEvictsWholeEntries()
    {
        a2ui::WidgetRegistry registry;
        a2ui::HostShell shell(registry);
        for (int i = 0; i < 82; ++i)
            QVERIFY(!shell.applySurface(QByteArrayLiteral("{")).applied);
        QCOMPARE(shell.statusPanel()->blockCount(), 80);
        QCOMPARE(shell.statusPanel()->extraSelections().size(), 80);
        const QString log = shell.statusPanel()->toPlainText();
        QVERIFY(log.startsWith("  #82"));
        QVERIFY(log.contains("  #03"));
        QVERIFY(!log.contains("  #02"));
        QCOMPARE(log.count(QStringLiteral("原始诊断")), 80);
    }

    void staticThemeAndChineseFontFallbackAreHostControlled()
    {
        const a2ui::ThemeResult result = a2ui::applyHostTheme(qApp);
        QVERIFY(result.loaded);
        QVERIFY(!qApp->styleSheet().isEmpty());
        QCOMPARE(qApp->property("a2ui.hostTheme").toString(),
                 QStringLiteral("controlled-workbench-v2"));
        QVERIFY(!result.fontFamily.isEmpty());
    }

    void restoresVersionedDefaultResourceTransactionally()
    {
        const a2ui::ThemeResult theme = a2ui::applyHostTheme(qApp);
        QVERIFY(theme.loaded);
        a2ui::WidgetRegistry registry;
        const QStringList types = QStringList()
            << QStringLiteral("Calculator") << QStringLiteral("CalculationHistory")
            << QStringLiteral("CalculationStats") << QStringLiteral("Clock")
            << QStringLiteral("NotePad");
        for (QStringList::const_iterator it = types.constBegin(); it != types.constEnd(); ++it) {
            QVERIFY(registry.registerFactory(*it, [](QWidget *parent) {
                return new QWidget(parent);
            }));
        }
        a2ui::HostShell shell(registry);
        QVERIFY(shell.restoreDefaultSurface());
        QVERIFY(!shell.currentSurfaceJson().isEmpty());
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("7 个节点")));
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("来源：默认")));
    }

    void documentFailuresAndCancellationKeepCurrentSurface()
    {
        const a2ui::ThemeResult theme = a2ui::applyHostTheme(qApp);
        QVERIFY(theme.loaded);
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            return new QWidget(parent);
        }));
        const QByteArray valid = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");

        QTcpServer validationServer;
        QVERIFY(validationServer.listen(QHostAddress::LocalHost));
        hostReplyOnce(&validationServer,
            QByteArrayLiteral("{\"error\":{\"code\":\"invalid_surface_document\",\"message\":\"bad graph\",\"diagnostics\":[\"bad graph\"]}}"), 422);
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl",
            QUrl(QStringLiteral("http://127.0.0.1:%1").arg(validationServer.serverPort())));
        a2ui::HostShell shell(registry);
        QVERIFY(shell.applySurface(valid).applied);
        const QByteArray before = shell.currentSurfaceJson();
        QWidget *active = shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(!shell.exportCurrentSurface(QString()));
        QCOMPARE(shell.currentSurfaceJson(), before);
        QVERIFY(shell.importSurfaceDocument(QByteArrayLiteral("{")));
        QTRY_COMPARE_WITH_TIMEOUT(shell.progressLabel()->text(), QStringLiteral("文档操作失败"), 1000);
        QCOMPARE(shell.currentSurfaceJson(), before);
        QCOMPARE(shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly), active);

        QVERIFY(!shell.restoreDefaultSurface());
        QCOMPARE(shell.currentSurfaceJson(), before);
        QCOMPARE(shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly), active);
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void exportWriteFailureDoesNotCreateSuccessOrChangePage()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray canonical = QByteArrayLiteral(
            "{\n  \"version\": \"0.1\",\n  \"surfaceId\": \"main\",\n"
            "  \"root\": \"clock-main\",\n  \"nodes\": [{\"id\":\"clock-main\",\"type\":\"Clock\"}]\n}\n");
        hostReplyOnce(&server, canonical, 200);
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl",
            QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())));
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            return new QWidget(parent);
        }));
        a2ui::HostShell shell(registry);
        const QByteArray valid = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(valid).applied);
        const QByteArray before = shell.currentSurfaceJson();
        QVERIFY(shell.exportCurrentSurface(QStringLiteral("/proc/a2ui-no-write/surface.json")));
        QTRY_COMPARE_WITH_TIMEOUT(shell.progressLabel()->text(), QStringLiteral("导出失败"), 1000);
        QCOMPARE(shell.currentSurfaceJson(), before);
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void capabilityFailurePreservesPageAndNextValidCompositionRecovers()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray capabilityError = QByteArrayLiteral(
            "{\"error\":{\"code\":\"unsupported_capability\","
            "\"message\":\"Requested capability appearance.style is not supported; no new page was applied\","
            "\"diagnostics\":[\"appearance.style\"],\"stage\":\"intent\","
            "\"reason\":\"appearance.style\",\"retryable\":false}}");
        const QByteArray validResponse = QByteArrayLiteral(
            "{\"surface\":{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Row\",\"children\":[\"clock-main\",\"calculator-new\"]},"
            "{\"id\":\"clock-main\",\"type\":\"Clock\"},"
            "{\"id\":\"calculator-new\",\"type\":\"Calculator\"}]}}");
        int nextResponse = 0;
        hostReplySequence(&server,
            QList<QPair<int, QByteArray> >()
                << qMakePair(422, capabilityError)
                << qMakePair(200, validResponse),
            &nextResponse);

        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl",
            QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())));
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            QLineEdit *editor = new QLineEdit(parent);
            editor->setText(QStringLiteral("初始状态"));
            return editor;
        }));
        QVERIFY(registry.registerFactory(QStringLiteral("Calculator"), [](QWidget *parent) {
            return new QWidget(parent);
        }));
        a2ui::HostShell shell(registry);
        const QByteArray initial = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(initial).applied);
        QWidget *active = shell.surfaceHost()->findChild<QWidget *>(
            QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(active);
        QLineEdit *editor = qobject_cast<QLineEdit *>(active);
        if (!editor) {
            editor = active->findChild<QLineEdit *>();
        }
        QVERIFY(editor);
        editor->setText(QStringLiteral("未提交内容"));
        const QByteArray before = shell.currentSurfaceJson();
        const QString themeBefore = qApp->styleSheet();

        shell.promptInput()->setText(QStringLiteral("把背景改成蓝色"));
        shell.composeButton()->click();
        QTRY_COMPARE_WITH_TIMEOUT(shell.progressLabel()->text(), QStringLiteral("编排失败"), 1000);
        QCOMPARE(shell.currentSurfaceJson(), before);
        QCOMPARE(shell.surfaceHost()->findChild<QWidget *>(
            QString(), Qt::FindDirectChildrenOnly), active);
        QCOMPARE(editor->text(), QStringLiteral("未提交内容"));
        QCOMPARE(qApp->styleSheet(), themeBefore);
        QVERIFY(shell.statusSummary()->text().contains(QStringLiteral("颜色、字体或 QSS")));
        QVERIFY(shell.statusSummary()->text().contains(QStringLiteral("均未更改")));
        QVERIFY(shell.statusPanel()->toPlainText().contains(
            QStringLiteral("unsupported_capability")));
        QVERIFY(shell.composeButton()->isEnabled());
        QVERIFY(shell.importButton()->isEnabled());
        QVERIFY(shell.exportButton()->isEnabled());
        QVERIFY(shell.restoreDefaultButton()->isEnabled());

        shell.promptInput()->setText(QStringLiteral("把两个组件左右排列"));
        shell.composeButton()->click();
        QTRY_COMPARE_WITH_TIMEOUT(shell.progressLabel()->text(), QStringLiteral("编排成功"), 1000);
        QVERIFY(shell.currentSurfaceJson().contains("\"type\":\"Row\""));
        QVERIFY(shell.composeButton()->isEnabled());
        QVERIFY(shell.importButton()->isEnabled());
        QVERIFY(shell.exportButton()->isEnabled());
        QVERIFY(shell.restoreDefaultButton()->isEnabled());
        QCOMPARE(nextResponse, 2);
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void intentUncertainExplainsRewriteAndPreservesPage()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray uncertain = QByteArrayLiteral(
            "{\"error\":{\"code\":\"intent_uncertain\","
            "\"message\":\"Intent could not be verified\","
            "\"diagnostics\":[\"opaque\"],\"stage\":\"intent\","
            "\"reason\":\"intent.uncertain\",\"retryable\":true}}");
        hostReplyOnce(&server, uncertain, 422);
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl",
            QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())));
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            return new QWidget(parent);
        }));
        a2ui::HostShell shell(registry);
        const QByteArray initial = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(initial).applied);
        const QByteArray before = shell.currentSurfaceJson();
        shell.promptInput()->setText(QStringLiteral("这个页面看起来如何"));
        shell.composeButton()->click();
        QTRY_COMPARE_WITH_TIMEOUT(shell.progressLabel()->text(), QStringLiteral("编排失败"), 1000);
        QCOMPARE(shell.currentSurfaceJson(), before);
        QVERIFY(shell.statusSummary()->text().contains(QStringLiteral("无法可靠转换为受控布局")));
        QVERIFY(shell.statusSummary()->text().contains(QStringLiteral("Row/Column")));
        QVERIFY(shell.composeButton()->isEnabled());
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void compositionCanBeCancelledAndRetried()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        const QVariant previousTimeout = qApp->property("a2ui.compositionApiTimeoutMs");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        qApp->setProperty("a2ui.compositionApiTimeoutMs", 5000);
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            return new QWidget(parent);
        }));
        a2ui::HostShell shell(registry);
        const QByteArray initial = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(initial).applied);
        shell.resize(900, 700);
        shell.show();
        QCoreApplication::processEvents();
        QVERIFY(shell.cancelComposeButton());
        QVERIFY(!shell.cancelComposeButton()->isVisible());
        QVERIFY(shell.cancelComposeButton()->isEnabled() == false);
        shell.promptInput()->setText(QStringLiteral("慢慢编排"));
        shell.composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 1);
        QTRY_VERIFY(shell.cancelComposeButton()->isVisible());
        QVERIFY(shell.cancelComposeButton()->isEnabled());
        QVERIFY(!shell.composeButton()->isEnabled());
        QVERIFY(!shell.importButton()->isEnabled());
        QVERIFY(!shell.exportButton()->isEnabled());
        const QByteArray before = shell.currentSurfaceJson();
        QWidget *active = shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(active);
        shell.cancelComposeButton()->click();
        QTRY_VERIFY(!shell.isBusy());
        QTRY_VERIFY(server.count("POST /compose/") >= 1);
        QCOMPARE(shell.progressLabel()->text(), QStringLiteral("已终止编排"));
        QVERIFY(!shell.cancelComposeButton()->isVisible());
        QVERIFY(shell.composeButton()->isEnabled());
        QVERIFY(shell.importButton()->isEnabled());
        QVERIFY(shell.exportButton()->isEnabled());
        QCOMPARE(shell.currentSurfaceJson(), before);
        QCOMPARE(shell.surfaceHost()->findChild<QWidget *>(QString(), Qt::FindDirectChildrenOnly), active);
        QVERIFY(shell.statusPanel()->toPlainText().contains(QStringLiteral("composition_cancelled")));
        server.reply(server.index("POST /compose "),
            QByteArrayLiteral("{\"surface\":{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"r\",\"nodes\":[{\"id\":\"r\",\"type\":\"Row\",\"children\":[\"clock-main\"]},{\"id\":\"clock-main\",\"type\":\"Clock\"}]}}"));
        QTest::qWait(100);
        QCOMPARE(shell.progressLabel()->text(), QStringLiteral("已终止编排"));
        QCOMPARE(shell.currentSurfaceJson(), before);

        shell.promptInput()->setText(QStringLiteral("重新编排"));
        shell.composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 2);
        QTRY_VERIFY(shell.cancelComposeButton()->isVisible());
        QVERIFY(server.reply(lastRequestIndex(server, "POST /compose "),
            QByteArrayLiteral("{\"surface\":{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"r\",\"nodes\":[{\"id\":\"r\",\"type\":\"Row\",\"children\":[\"clock-main\"]},{\"id\":\"clock-main\",\"type\":\"Clock\"}]}}")));
        QTRY_COMPARE(shell.progressLabel()->text(), QStringLiteral("编排成功"));
        QVERIFY(!shell.isBusy());
        QVERIFY(!shell.cancelComposeButton()->isVisible());
        QVERIFY(shell.currentSurfaceJson().contains("Row"));
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
        qApp->setProperty("a2ui.compositionApiTimeoutMs", previousTimeout);
    }

    void layoutEditHandlesStayLightAndReserveTitleSpace()
    {
        const a2ui::ThemeResult theme = a2ui::applyHostTheme(qApp);
        QVERIFY(theme.loaded);
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            QWidget *card = new QWidget(parent);
            card->setObjectName(QStringLiteral("businessCard"));
            auto *layout = new QVBoxLayout(card);
            auto *header = new QHBoxLayout;
            auto *title = new QLabel(QStringLiteral("当前时间"), card);
            title->setObjectName(QStringLiteral("businessCardTitle"));
            header->addWidget(title, 1);
            layout->addLayout(header);
            return card;
        }));
        a2ui::HostShell shell(registry);
        const QByteArray surface = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(surface).applied);
        shell.resize(900, 700);
        shell.show();
        shell.setLayoutEditing(true);
        QTRY_VERIFY(shell.isLayoutEditing());
        QCoreApplication::processEvents();
        const QList<QWidget *> handles = shell.surfaceHost()->findChildren<QWidget *>(
            QStringLiteral("layoutEditHandle"));
        QCOMPARE(handles.size(), 1);
        QWidget *handle = handles.first();
        QPushButton *drag = handle->findChild<QPushButton *>(QStringLiteral("layoutDragHandle"));
        QPushButton *remove = handle->findChild<QPushButton *>(QStringLiteral("layoutDeleteHandle"));
        QVERIFY(drag && remove);
        QVERIFY(!drag->icon().isNull());
        QVERIFY(!remove->icon().isNull());
        QVERIFY(drag->focusPolicy() != Qt::NoFocus);
        QVERIFY(remove->focusPolicy() != Qt::NoFocus);
        QVERIFY(!drag->accessibleName().isEmpty());
        QVERIFY(!remove->accessibleName().isEmpty());
        QVERIFY(drag->text() == QStringLiteral("拖动"));
        QVERIFY(remove->text() == QStringLiteral("移除"));
        QLabel *title = shell.surfaceHost()->findChild<QLabel *>(QStringLiteral("businessCardTitle"));
        QVERIFY(title);
        const QRect titleRect(title->mapTo(shell.surfaceHost(), QPoint()), title->size());
        QVERIFY(!titleRect.intersects(handle->geometry()));
        const QString styles = qApp->styleSheet();
        QVERIFY(styles.contains(QStringLiteral("QWidget#layoutEditHandle")));
        QVERIFY(styles.contains(QStringLiteral("QWidget#layoutEditHandle QPushButton:hover")));
        QVERIFY(styles.contains(QStringLiteral("QWidget#layoutEditHandle QPushButton:pressed")));
        QVERIFY(styles.contains(QStringLiteral("QWidget#layoutEditHandle QPushButton:focus")));
        QVERIFY(styles.contains(QStringLiteral("QWidget#layoutEditHandle QPushButton:disabled")));
        QVERIFY(styles.contains(QStringLiteral("#F7FAFB")));
        QApplication::setActiveWindow(&shell);
        remove->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(remove->hasFocus());
        shell.setLayoutEditing(false);
        QTRY_VERIFY(!shell.isLayoutEditing());
        QVERIFY(shell.surfaceHost()->findChildren<QWidget *>(QStringLiteral("layoutEditHandle")).isEmpty());
    }

    void controllerFitsNineHundredBySevenHundredAndSurfaceRemainsScrollable()
    {
        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) {
            QWidget *widget = new QWidget(parent);
            widget->setMinimumSize(1200, 900);
            return widget;
        }));
        a2ui::HostShell shell(registry);
        const QByteArray surface = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"clock-main\",\"nodes\":["
            "{\"id\":\"clock-main\",\"type\":\"Clock\"}]}");
        QVERIFY(shell.applySurface(surface).applied);
        shell.resize(900, 700);
        shell.show();
        QCoreApplication::processEvents();
        QVERIFY(shell.promptInput()->geometry().isValid());
        QVERIFY(shell.composeButton()->geometry().isValid());
        QVERIFY(!shell.promptInput()->geometry().intersects(shell.composeButton()->geometry()));
        QVERIFY(shell.surfaceScrollArea()->verticalScrollBar()->maximum() > 0);
    }
};

QTEST_MAIN(HostShellTest)
#include "test_host_shell.moc"
