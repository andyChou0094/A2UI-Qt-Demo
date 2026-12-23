#include "HostShell.h"
#include "CompositionClient.h"
#include "DemoWidgetRegistration.h"
#include "CalculationWidgets.h"
#include "CalculationService.h"
#include "ComponentCatalog.h"
#include "LocalToolWidgets.h"
#include "MonitoringRegistration.h"
#include "MonitoringService.h"
#include "Theme.h"
#include "WidgetRegistry.h"

#include <QCoreApplication>
#include <QFile>
#include <QElapsedTimer>
#include <QDateTime>
#include <QTimer>
#include <memory>
#include <vector>
#include <QSaveFile>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QScrollArea>
#include <QScrollBar>
#include <QStringList>
#include <QtTest>

namespace {

QStringList *gCriticalWarnings = 0;

void captureCriticalWarnings(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (gCriticalWarnings
            && (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
            && (message.contains(QStringLiteral("QLayout"))
                || message.contains(QStringLiteral("QObject::"))
                || message.contains(QStringLiteral("QWidget::"))
                || message.contains(QStringLiteral("ASSERT"), Qt::CaseInsensitive)
                || message.contains(QStringLiteral("cannot"), Qt::CaseInsensitive))) {
        gCriticalWarnings->append(message);
    }
}

QMap<QString, QWidget *> businessWidgets(a2ui::HostShell &shell)
{
    QMap<QString, QWidget *> result;
    for (QWidget *widget : shell.surfaceHost()->findChildren<QWidget *>()) {
        const QString id = widget->property("a2uiNodeId").toString();
        if (!id.isEmpty() && !widget->property("componentType").toString().isEmpty()) {
            result.insert(id, widget);
        }
    }
    return result;
}

QString seedState(QWidget *widget)
{
    if (a2ui::Calculator *calc = qobject_cast<a2ui::Calculator *>(widget)) {
        calc->setInputText(QStringLiteral("42+7"));
        return calc->inputText();
    }
    if (a2ui::NotePad *notes = qobject_cast<a2ui::NotePad *>(widget)) {
        notes->setText(QStringLiteral("未提交的笔记"));
        return notes->text();
    }
    if (a2ui::CalculationHistory *history = qobject_cast<a2ui::CalculationHistory *>(widget)) {
        history->setRecords(QStringList() << QStringLiteral("1+1=2"));
        history->selectRow(0);
        history->setNoteText(QStringLiteral("未提交备注"));
        return history->noteText();
    }
    if (a2ui::CalculationStats *stats = qobject_cast<a2ui::CalculationStats *>(widget)) {
        stats->setSummary(7, QStringLiteral("7+1=8"));
        return stats->latest();
    }
    return QStringLiteral("running");
}

QString readState(QWidget *widget)
{
    if (a2ui::Calculator *calc = qobject_cast<a2ui::Calculator *>(widget))
        return calc->inputText();
    if (a2ui::NotePad *notes = qobject_cast<a2ui::NotePad *>(widget))
        return notes->text();
    if (a2ui::CalculationHistory *history = qobject_cast<a2ui::CalculationHistory *>(widget))
        return history->noteText();
    if (a2ui::CalculationStats *stats = qobject_cast<a2ui::CalculationStats *>(widget))
        return stats->latest();
    if (a2ui::Clock *clock = qobject_cast<a2ui::Clock *>(widget))
        return clock->isRunning() ? QStringLiteral("running") : QString();
    return QString();
}

void replyToComposition(QTcpServer &server, int status, const QByteArray &body)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, status, body]() {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, status, body]() {
            QByteArray request = socket->property("requestBytes").toByteArray() + socket->readAll();
            socket->setProperty("requestBytes", request);
            const int headerEnd = request.indexOf("\r\n\r\n");
            if (headerEnd < 0)
                return;
            int length = 0;
            for (const QByteArray &line : request.left(headerEnd).split('\n')) {
                if (line.toLower().startsWith("content-length:"))
                    length = line.mid(15).trimmed().toInt();
            }
            if (request.size() < headerEnd + 4 + length)
                return;
            socket->write(QByteArrayLiteral("HTTP/1.1 ") + QByteArray::number(status)
                + (status == 200 ? " OK\r\n" : " Unprocessable Entity\r\n")
                + "Content-Type: application/json\r\nConnection: close\r\nContent-Length: "
                + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    });
}


} // namespace

class SurfaceBatchRenderingTest : public QObject
{
    Q_OBJECT

private slots:

    void liveConcurrentComposition()
    {
        const QString inputPath = qEnvironmentVariable("A2UI_LIVE_COMPOSITION_INPUT");
        if (inputPath.isEmpty()) QSKIP("Live composition requires the budgeted evaluation runner");
        const QString outputPath = qEnvironmentVariable("A2UI_LIVE_COMPOSITION_OUTPUT");
        const QUrl baseUrl(qEnvironmentVariable("A2UI_LIVE_COMPOSITION_URL"));
        const int timeout = qEnvironmentVariableIntValue("A2UI_LIVE_COMPOSITION_TIMEOUT_MS");
        QFile input(inputPath);
        QVERIFY(input.open(QIODevice::ReadOnly));
        const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
        QVERIFY(document.isArray());
        QVERIFY(baseUrl.isValid() && timeout > 0 && !outputPath.isEmpty());
        a2ui::ComponentCatalog catalog;
        QString error;
        QVERIFY2(a2ui::ComponentCatalog::load(&catalog, &error), qPrintable(error));
        qApp->setProperty("a2ui.catalogDigest", catalog.digest);
        qApp->setProperty("a2ui.compositionApiBaseUrl", baseUrl);
        qApp->setProperty("a2ui.compositionApiTimeoutMs", timeout);
        QVERIFY(a2ui::applyHostTheme(qApp).loaded);
        const QString theme = qApp->styleSheet();
        const QString font = qApp->font().toString();

        struct Workspace {
            explicit Workspace(const QUrl &url)
                : service(a2ui::CalculationServiceConfig(url, 5000)) {}
            a2ui::CalculationService service;
            a2ui::WidgetRegistry registry;
            std::unique_ptr<a2ui::HostShell> shell;
            QJsonObject sample;
            QJsonObject result;
            QMap<QString, QPointer<QWidget>> original;
            QMap<QString, QString> drafts;
            QElapsedTimer timer;
            QByteArray initial;
            bool finished = false;
        };
        QJsonArray rows;
        for (const QJsonValue &groupValue : document.array()) {
            const QJsonObject group = groupValue.toObject();
            const QJsonArray samples = group.value("samples").toArray();
            std::vector<std::unique_ptr<Workspace>> workspaces;
            QSet<QWidget *> distinctWidgets;
            for (const QJsonValue &sampleValue : samples) {
                auto workspace = std::make_unique<Workspace>(baseUrl);
                Workspace *w = workspace.get();
                w->sample = sampleValue.toObject();
                QVERIFY(a2ui::registerCalculationWidgets(w->registry, &w->service, nullptr));
                QVERIFY(a2ui::registerLocalToolWidgets(w->registry, nullptr));
                QVERIFY2(catalog.matches(w->registry, &error), qPrintable(error));
                w->shell.reset(new a2ui::HostShell(w->registry, a2ui::SurfaceValidator(catalog.multiplicity)));
                w->shell->resize(900, 700);
                w->shell->show();
                const QByteArray current = QJsonDocument(w->sample.value("currentSurface").toObject()).toJson(QJsonDocument::Compact);
                QVERIFY(w->shell->applySurface(current).applied);
                w->initial = w->shell->currentSurfaceJson();
                const auto before = businessWidgets(*w->shell);
                for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
                    QVERIFY(!distinctWidgets.contains(it.value()));
                    distinctWidgets.insert(it.value());
                    w->original.insert(it.key(), it.value());
                    if (auto *calc = qobject_cast<a2ui::Calculator *>(it.value())) {
                        calc->setInputText("42+7");
                        w->drafts.insert(it.key(), calc->inputText());
                    } else if (auto *note = qobject_cast<a2ui::NotePad *>(it.value())) {
                        note->setText(w->sample.value("id").toString());
                        w->drafts.insert(it.key(), note->text());
                    }
                }
                w->result = QJsonObject{{"id", w->sample.value("id")}, {"wave", group.value("id")},
                                        {"rendererCalls", 0}, {"rendererSeconds", 0.0},
                                        {"noticeCode", ""}, {"errorCode", ""}};
                auto *client = w->shell->findChild<a2ui::CompositionClient *>();
                QVERIFY(client);
                connect(client, &a2ui::CompositionClient::surfaceApplyFinished, w->shell.get(),
                        [w](bool, qint64 elapsed) {
                    w->result["rendererCalls"] = w->result.value("rendererCalls").toInt() + 1;
                    w->result["rendererSeconds"] = elapsed / 1000.0;
                });
                connect(client, &a2ui::CompositionClient::compositionNotice, w->shell.get(),
                        [w](const QString &code) { w->result["noticeCode"] = code; });
                const auto finish = [w](bool success, const QString &code) {
                    if (w->finished) {
                        w->result["duplicateTerminal"] = true;
                        return;
                    }
                    w->finished = true;
                    w->result["applied"] = success;
                    w->result["errorCode"] = code;
                    w->result["endToEndSeconds"] = w->timer.nsecsElapsed() / 1.0e9;
                    w->result["finishedEpochMs"] = double(QDateTime::currentMSecsSinceEpoch());
                };
                connect(client, &a2ui::CompositionClient::compositionApplied, w->shell.get(),
                        [finish](const QByteArray &) { finish(true, QString()); });
                connect(client, &a2ui::CompositionClient::compositionFailed, w->shell.get(),
                        [finish](const QString &code, const QString &) { finish(false, code); });
                w->shell->promptInput()->setText(w->sample.value("prompt").toString());
                workspaces.push_back(std::move(workspace));
            }
            QCoreApplication::processEvents();
            QElapsedTimer waveTimer;
            waveTimer.start();
            int guiTicks = 0;
            QTimer heartbeat;
            heartbeat.setInterval(50);
            connect(&heartbeat, &QTimer::timeout, &heartbeat, [&guiTicks]() { ++guiTicks; });
            heartbeat.start();
            for (const auto &w : workspaces) {
                w->timer.start();
                w->result["startedEpochMs"] = double(QDateTime::currentMSecsSinceEpoch());
                w->shell->composeButton()->click();
            }
            const auto complete = [&]() {
                for (const auto &w : workspaces) if (!w->finished) return false;
                return true;
            };
            QTRY_VERIFY_WITH_TIMEOUT(complete(), timeout + 5000);
            heartbeat.stop();
            for (const auto &w : workspaces) {
                const bool success = w->result.value("applied").toBool();
                const auto after = businessWidgets(*w->shell);
                const QJsonObject current = QJsonDocument::fromJson(w->shell->currentSurfaceJson()).object();
                bool statePreserved = true;
                int expectedLeaves = 0;
                for (const QJsonValue &nodeValue : current.value("nodes").toArray()) {
                    const QJsonObject node = nodeValue.toObject();
                    const QString id = node.value("id").toString();
                    const QString type = node.value("type").toString();
                    if (type == "Row" || type == "Column") continue;
                    ++expectedLeaves;
                    if (!after.contains(id) || after[id]->property("componentType").toString() != type)
                        statePreserved = false;
                    if (w->original.contains(id) && w->original[id] != after.value(id))
                        statePreserved = false;
                    if (w->drafts.contains(id) && after.value(id) && readState(after[id]) != w->drafts[id])
                        statePreserved = false;
                }
                w->result["surface"] = current;
                w->result["pagePreserved"] = w->shell->currentSurfaceJson() == w->initial;
                w->result["businessStatePreserved"] = statePreserved && expectedLeaves == after.size();
                w->result["themePreserved"] = theme == qApp->styleSheet() && font == qApp->font().toString();
                w->result["buttonsRestored"] = w->shell->composeButton()->isEnabled()
                    && w->shell->importButton()->isEnabled() && w->shell->exportButton()->isEnabled()
                    && w->shell->restoreDefaultButton()->isEnabled() && w->shell->layoutEditButton()->isEnabled();
                w->result["diagnosticShown"] = w->shell->statusPanel()->toPlainText().contains(
                    w->result.value(success ? "noticeCode" : "errorCode").toString());
                w->result["waveSeconds"] = waveTimer.nsecsElapsed() / 1.0e9;
                w->result["guiHeartbeatTicks"] = guiTicks;
                rows.append(w->result);
            }
            QSaveFile output(outputPath);
            QVERIFY(output.open(QIODevice::WriteOnly));
            QVERIFY(output.write(QJsonDocument(rows).toJson()) > 0);
            QVERIFY(output.commit());
            qInfo("Live wave %s completed, %d requests, %.3f s",
                  qPrintable(group.value("id").toString()), samples.size(), waveTimer.nsecsElapsed() / 1.0e9);
        }
    }

    void replayHttpResults()
    {
        const QString inputPath = qEnvironmentVariable("A2UI_REPLAY_INPUT");
        const QString outputPath = qEnvironmentVariable("A2UI_REPLAY_OUTPUT");
        QJsonArray samples;
        if (!inputPath.isEmpty()) {
            QFile input(inputPath);
            QVERIFY(input.open(QIODevice::ReadOnly));
            const QJsonDocument document = QJsonDocument::fromJson(input.readAll());
            QVERIFY(document.isArray());
            samples = document.array();
        } else {
            QFile fixture(QStringLiteral(A2UI_SOURCE_DIR "/shared/fixtures/surface-spec/valid/nested-2x2.json"));
            QVERIFY(fixture.open(QIODevice::ReadOnly));
            const QJsonObject current = QJsonDocument::fromJson(fixture.readAll()).object();
            const QStringList codes = QStringList() << QStringLiteral("ambiguous_layout")
                    << QStringLiteral("ambiguous_layout_fallback") << QStringLiteral("unknown_component")
                    << QStringLiteral("non_layout_request") << QStringLiteral("invalid_response")
                    << QStringLiteral("invalid_surface") << QStringLiteral("invalid_layout_plan");
            for (const QString &code : codes) {
                QJsonObject sample{{"id", code}, {"currentSurface", current}, {"prompt", "调整布局"}};
                QJsonObject body;
                const bool rejected = code == "unknown_component" || code == "non_layout_request"
                    || code == "invalid_layout_plan";
                if (code == "invalid_layout_plan") {
                    sample.insert("currentSurface", QJsonObject{{"version", "0.1"}, {"surfaceId", "main"},
                        {"root", "root"}, {"nodes", QJsonArray{QJsonObject{{"id", "root"},
                            {"type", "Column"}, {"children", QJsonArray()}}}}});
                }
                if (rejected) {
                    body.insert("error", QJsonObject{{"code", code}, {"message", code == "invalid_layout_plan"
                        ? QStringLiteral("No usable layout was generated; specify registered components and directions")
                        : QStringLiteral("rejected")}});
                } else {
                    body.insert("surface", code == "invalid_surface" ? QJsonObject() : current);
                    body.insert("notice", QJsonObject{{"code", code == "invalid_surface"
                        ? QStringLiteral("ambiguous_layout_fallback") : code}});
                }
                sample.insert("httpStatus", rejected ? 422 : 200);
                sample.insert("body", body);
                samples.append(sample);
            }
        }

        QVERIFY(a2ui::applyHostTheme(qApp).loaded);
        QJsonArray rows;
        for (const QJsonValue &value : samples) {
            const QJsonObject sample = value.toObject();
            const QJsonObject body = sample.value("body").toObject();
            const QByteArray response = QJsonDocument(body).toJson(QJsonDocument::Compact);
            const QByteArray current = QJsonDocument(sample.value("currentSurface").toObject())
                .toJson(QJsonDocument::Compact);
            QTcpServer server;
            QVERIFY(server.listen(QHostAddress::LocalHost));
            qApp->setProperty("a2ui.compositionApiBaseUrl",
                              QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()));
            qApp->setProperty("a2ui.compositionApiTimeoutMs", 3000);
            replyToComposition(server, sample.value("httpStatus").toInt(), response);
            a2ui::WidgetRegistry registry;
            const bool monitoringProfile = qgetenv("A2UI_REPLAY_PROFILE") == QByteArrayLiteral("monitoring");
            a2ui::MonitoringService monitoring(QUrl("http://127.0.0.1:1"));
            QMap<QString, bool> types;
            if (monitoringProfile) {
                QVERIFY(a2ui::registerMonitoringWidgets(registry, &monitoring, nullptr));
                for (const QString &type : registry.types())
                    types.insert(type, type != QStringLiteral("MonitoringPointList") &&
                                       type != QStringLiteral("AlarmDetail"));
            } else {
                QVERIFY(a2ui::registerDemoWidgetFactories(registry));
                for (const QString &type : registry.types()) types.insert(type, true);
            }
            a2ui::HostShell shell(registry, a2ui::SurfaceValidator(types));
            shell.resize(900, 700);
            shell.show();
            QVERIFY(shell.applySurface(current).applied);
            QCoreApplication::processEvents();
            const QString theme = qApp->styleSheet();
            const QString font = qApp->font().toString();
            QMap<QString, QPointer<QWidget> > original;
            QMap<QString, QString> states;
            const QMap<QString, QWidget *> before = businessWidgets(shell);
            for (const QString &id : before.keys()) {
                original.insert(id, before[id]);
                states.insert(id, seedState(before[id]));
            }
            a2ui::CompositionClient *client = shell.findChild<a2ui::CompositionClient *>();
            QVERIFY(client);
            QSignalSpy applied(client, &a2ui::CompositionClient::compositionApplied);
            QSignalSpy failed(client, &a2ui::CompositionClient::compositionFailed);
            QSignalSpy renderer(client, &a2ui::CompositionClient::surfaceApplyFinished);
            QSignalSpy notice(client, &a2ui::CompositionClient::compositionNotice);
            shell.promptInput()->setText(sample.value("prompt").toString());
            QElapsedTimer replayTimer;
            replayTimer.start();
            shell.composeButton()->click();
            QTRY_VERIFY_WITH_TIMEOUT(applied.count() + failed.count() == 1, 5000);
            const double replaySeconds = replayTimer.elapsed() / 1000.0;
            const bool success = applied.count() == 1;
            const QMap<QString, QWidget *> after = businessWidgets(shell);
            bool statePreserved = true;
            const QJsonObject expected = success ? body.value("surface").toObject()
                                                 : sample.value("currentSurface").toObject();
            QSet<QString> expectedIds;
            for (const QJsonValue &nodeValue : expected.value("nodes").toArray()) {
                const QJsonObject node = nodeValue.toObject();
                const QString id = node.value("id").toString();
                const QString type = node.value("type").toString();
                if (type == "Row" || type == "Column")
                    continue;
                expectedIds.insert(id);
                if (!after.contains(id) || after[id]->property("componentType").toString() != type)
                    statePreserved = false;
                if (original.contains(id) && (original[id] != after.value(id)
                        || !after.value(id) || readState(after.value(id)) != states[id]))
                    statePreserved = false;
            }
            statePreserved = statePreserved && after.size() == expectedIds.size();
            const bool pagePreserved = shell.currentSurfaceJson() == current;
            const bool themePreserved = theme == qApp->styleSheet() && font == qApp->font().toString();
            const bool buttonsReady = shell.composeButton()->isEnabled() && shell.importButton()->isEnabled()
                && shell.exportButton()->isEnabled() && shell.restoreDefaultButton()->isEnabled();
            const QString errorCode = failed.isEmpty() ? QString() : failed.first().first().toString();
            const QString noticeCode = notice.isEmpty() ? QString() : notice.first().first().toString();
            const bool diagnosticShown = shell.statusPanel()->toPlainText().contains(
                success ? noticeCode : errorCode);
            rows.append(QJsonObject{{"id", sample.value("id")}, {"applied", success},
                {"rendererCalls", renderer.count()}, {"replaySeconds", replaySeconds},
                {"rendererSeconds", renderer.isEmpty()
                    ? 0.0 : renderer.first().at(1).toLongLong() / 1000.0},
                {"pagePreserved", pagePreserved}, {"businessStatePreserved", statePreserved},
                {"themePreserved", themePreserved}, {"buttonsRestored", buttonsReady},
                {"diagnosticShown", diagnosticShown}, {"errorCode", errorCode}, {"noticeCode", noticeCode}});
            if (!outputPath.isEmpty()) {
                QSaveFile output(outputPath);
                QVERIFY(output.open(QIODevice::WriteOnly));
                QVERIFY(output.write(QJsonDocument(rows).toJson()) > 0);
                QVERIFY(output.commit());
            }
            if (inputPath.isEmpty()) {
                const QString code = sample.value("id").toString();
                QCOMPARE(success, code.startsWith("ambiguous_layout"));
                QVERIFY(statePreserved && themePreserved && buttonsReady && diagnosticShown);
                if (!success) {
                    QVERIFY(pagePreserved);
                    QCOMPARE(errorCode, code);
                    QVERIFY(notice.isEmpty());
                    if (code == "invalid_layout_plan") {
                        QVERIFY(shell.statusPanel()->toPlainText().contains(QStringLiteral("本次未生成可用布局")));
                        QVERIFY(shell.statusPanel()->toPlainText().contains(QStringLiteral("已注册组件")));
                    }
                } else {
                    QCOMPARE(noticeCode, code);
                }
                QCOMPARE(renderer.count(), success || code == "invalid_surface" ? 1 : 0);
                // Verify a subsequent legal request after every outcome in the same HostShell.
                server.disconnect();
                replyToComposition(server, 200, QJsonDocument(QJsonObject{{"surface", expected}})
                    .toJson(QJsonDocument::Compact));
                shell.promptInput()->setText(QStringLiteral("保持当前布局"));
                shell.composeButton()->click();
                QTRY_COMPARE_WITH_TIMEOUT(applied.count(), success ? 2 : 1, 5000);
                QVERIFY(shell.composeButton()->isEnabled());
            }
        }
        qApp->setProperty("a2ui.compositionApiBaseUrl", QVariant());
        qApp->setProperty("a2ui.compositionApiTimeoutMs", QVariant());
    }

    void appliesEveryGeneratedSurfaceInOneHostShell()
    {
        QProcess generator;
        generator.start(QStringLiteral(A2UI_PYTHON_EXECUTABLE), QStringList()
            << QStringLiteral(A2UI_SOURCE_DIR "/scripts/generate_legal_surfaces.py")
            << QStringLiteral("--seed") << QStringLiteral("20260821"));
        QVERIFY(generator.waitForFinished(10000));
        QCOMPARE(generator.exitCode(), 0);
        const QJsonDocument corpus = QJsonDocument::fromJson(generator.readAllStandardOutput());
        QVERIFY(corpus.isObject());
        const QJsonArray samples = corpus.object().value(QStringLiteral("samples")).toArray();
        QVERIFY(samples.size() >= 20);

        a2ui::WidgetRegistry registry;
        const QStringList types = QStringList()
            << QStringLiteral("Calculator") << QStringLiteral("CalculationHistory")
            << QStringLiteral("CalculationStats") << QStringLiteral("Clock")
            << QStringLiteral("NotePad");
        for (QStringList::const_iterator it = types.constBegin(); it != types.constEnd(); ++it) {
            const QString type = *it;
            QVERIFY(registry.registerFactory(type, [type](QWidget *parent) {
                QWidget *widget = new QWidget(parent);
                widget->setProperty("componentType", type);
                widget->setMinimumSize(80, 60);
                return widget;
            }));
        }
        a2ui::HostShell shell(registry);
        shell.resize(900, 700);
        shell.show();
        QStringList criticalWarnings;
        gCriticalWarnings = &criticalWarnings;
        const QtMessageHandler previousHandler = qInstallMessageHandler(captureCriticalWarnings);

        for (int index = 0; index < samples.size(); ++index) {
            criticalWarnings.clear();
            const QJsonObject sample = samples.at(index).toObject();
            const QJsonObject surface = sample.value(QStringLiteral("surface")).toObject();
            const QByteArray bytes = QJsonDocument(surface).toJson(QJsonDocument::Compact);
            QVERIFY2(shell.applySurface(bytes).applied,
                     qPrintable(sample.value(QStringLiteral("id")).toString()));
            QCoreApplication::processEvents();
            int expectedLeaves = 0;
            QList<QWidget *> activeLeaves;
            const QJsonArray nodes = surface.value(QStringLiteral("nodes")).toArray();
            for (int nodeIndex = 0; nodeIndex < nodes.size(); ++nodeIndex) {
                const QJsonObject node = nodes.at(nodeIndex).toObject();
                const QString type = node.value(QStringLiteral("type")).toString();
                if (type == QStringLiteral("Row") || type == QStringLiteral("Column")) {
                    continue;
                }
                ++expectedLeaves;
                QWidget *leaf = 0;
                const QList<QWidget *> widgets = shell.surfaceHost()->findChildren<QWidget *>();
                for (QList<QWidget *>::const_iterator it = widgets.constBegin(); it != widgets.constEnd(); ++it) {
                    if ((*it)->property("a2uiNodeId").toString()
                            == node.value(QStringLiteral("id")).toString()) {
                        leaf = *it;
                        break;
                    }
                }
                QVERIFY(leaf != 0);
                QVERIFY(leaf->width() > 0);
                QVERIFY(leaf->height() > 0);
                activeLeaves.append(leaf);
            }
            for (int left = 0; left < activeLeaves.size(); ++left) {
                const QRect leftRect(activeLeaves.at(left)->mapTo(shell.surfaceHost(), QPoint(0, 0)),
                                     activeLeaves.at(left)->size());
                for (int right = left + 1; right < activeLeaves.size(); ++right) {
                    const QRect rightRect(activeLeaves.at(right)->mapTo(shell.surfaceHost(), QPoint(0, 0)),
                                          activeLeaves.at(right)->size());
                    const QRect overlap = leftRect.intersected(rightRect);
                    QVERIFY2(overlap.width() <= 1 || overlap.height() <= 1,
                             qPrintable(sample.value(QStringLiteral("id")).toString()));
                }
            }
            int actualLeaves = 0;
            const QList<QWidget *> widgets = shell.surfaceHost()->findChildren<QWidget *>();
            for (QList<QWidget *>::const_iterator it = widgets.constBegin(); it != widgets.constEnd(); ++it) {
                if (!(*it)->property("componentType").toString().isEmpty()) {
                    ++actualLeaves;
                }
            }
            QCOMPARE(actualLeaves, expectedLeaves);
            QVERIFY(shell.surfaceScrollArea()->widgetResizable());
            QVERIFY(shell.surfaceScrollArea()->horizontalScrollBar()->maximum() >= 0);
            QVERIFY(shell.surfaceScrollArea()->verticalScrollBar()->maximum() >= 0);
            QVERIFY2(criticalWarnings.isEmpty(), qPrintable(criticalWarnings.join(QStringLiteral("\n"))));
        }
        qInstallMessageHandler(previousHandler);
        gCriticalWarnings = 0;
    }
};

QTEST_MAIN(SurfaceBatchRenderingTest)
#include "test_surface_batch_rendering.moc"
