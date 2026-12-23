#include "ComponentCatalog.h"
#include "WidgetRegistry.h"
#include "WorkspaceController.h"
#include "MonitoringService.h"
#include "MonitoringRegistration.h"
#include "CalculationRegistration.h"
#include "LocalToolsRegistration.h"
#include "CalculationService.h"
#include "CalculationWidgets.h"
#include "LocalToolWidgets.h"
#include <QTimer>
#include <QSignalSpy>
#include "HostShell.h"
#include "Theme.h"
#include "ControlledHttpServer.h"
#include "TestSourceRoot.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QComboBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QLineEdit>
#include <QVBoxLayout>

#include <QPointer>
#include <QTemporaryFile>
#include <QTest>

namespace {

QByteArray read(const QString &relative)
{
    QFile file(a2ui_test::path(relative));
    if (!file.open(QIODevice::ReadOnly)) return {};
    return file.readAll();
}

QByteArray snapshot(int revision, bool confirmed, int temperature = 35,
                    const QString &instanceId = QStringLiteral("instance-one"))
{
    const QString observed = QStringLiteral("2026-01-01T00:00:00Z");
    const QJsonObject sample{{"temperature", temperature}, {"humidity", 60}, {"observedAt", observed}};
    QJsonObject point = sample;
    point.insert("id", "a");
    point.insert("name", "A");
    point.insert("trend", QJsonArray{sample});
    const QJsonObject second{{"id", "b"}, {"name", "B"}, {"temperature", 20}, {"humidity", 40},
        {"observedAt", observed}, {"trend", QJsonArray{}}};
    const QJsonObject alarm{{"id", "1"}, {"pointId", "a"}, {"temperature", 35},
        {"observedAt", observed}, {"acknowledged", confirmed}};
    return QJsonDocument(QJsonObject{{"instanceId", instanceId}, {"revision", revision},
        {"points", QJsonArray{point, second}}, {"alarms", QJsonArray{alarm}},
        {"observedAt", observed}}).toJson();
}

QWidget *node(QWidget *host, const QString &id)
{
    for (QWidget *widget : host->findChildren<QWidget *>())
        if (widget->property("a2uiNodeId").toString() == id) return widget;
    return nullptr;
}
}

class WidgetModulesTest : public QObject
{
    Q_OBJECT
private slots:
    void catalogRejectsMismatchedRegistration()
    {
        a2ui::ComponentCatalog catalog;
        QString error;
        QVERIFY2(a2ui::ComponentCatalog::load(&catalog, &error), qPrintable(error));
        a2ui::WidgetRegistry registry;
        QVERIFY(!catalog.matches(registry, &error));
        QVERIFY(a2ui::registerLocalToolWidgets(registry, &error));
        QVERIFY(!catalog.matches(registry, &error));
        QVERIFY(a2ui::registerCalculationWidgets(registry, nullptr, &error));
        a2ui::MonitoringService service(QUrl("http://127.0.0.1:1"));
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, &error));
        QVERIFY2(catalog.matches(registry, &error), qPrintable(error));
        QVERIFY(!registry.registerFactory(QStringLiteral("Clock"), [](QWidget *parent) { return new QWidget(parent); }));
        const a2ui::SurfaceValidator validator(catalog.multiplicity);
        QVERIFY(!validator.validate(QByteArrayLiteral(
            R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Row","children":["a","b"]},{"id":"a","type":"AlarmDetail"},{"id":"b","type":"AlarmDetail"}]})")).isValid);
    }

    void independentNewTypeAndLegacyAdapterRequireOnlyMetadataAndFactories()
    {
        // Build an isolated Catalog from the same example metadata used by
        // the Backend extension-compiler test. No production type is added.
        const auto metadata = QJsonDocument::fromJson(read("shared/fixtures/widget-integration/inspection_example.json")).object();
        QTemporaryFile file;
        QVERIFY(file.open());
        const QJsonObject effective{{"catalogVersion", "0.2"},
            {"modules", QJsonArray{"inspection_example"}}, {"defaultPreset", "empty"},
            {"components", metadata.value("components")}};
        file.write(QJsonDocument(effective).toJson());
        QVERIFY(file.flush());
        const QByteArray previous = qgetenv("A2UI_CATALOG_PATH");
        qputenv("A2UI_CATALOG_PATH", file.fileName().toLocal8Bit());
        a2ui::ComponentCatalog catalog;
        QString error;
        const bool loaded = a2ui::ComponentCatalog::load(&catalog, &error);
        if (previous.isEmpty()) qunsetenv("A2UI_CATALOG_PATH");
        else qputenv("A2UI_CATALOG_PATH", previous);
        QVERIFY2(loaded, qPrintable(error));

        a2ui::WidgetRegistry registry;
        QVERIFY(registry.registerFactory("InspectionInput", [](QWidget *parent) {
            return new QLineEdit(parent);
        }));
        QVERIFY(registry.registerAdapterFactory("LegacyInspectionPanel", [](QWidget *parent) {
            // Standalone legacy widget; the adapter controls ownership and embedding.
            QLineEdit *legacy = new QLineEdit;
            legacy->setWindowTitle("Standalone legacy inspection");
            QWidget *adapter = new QWidget(parent);
            auto *layout = new QVBoxLayout(adapter);
            legacy->setParent(adapter, Qt::Widget);
            legacy->setObjectName("legacyInput");
            layout->addWidget(legacy);
            return adapter;
        }));
        QVERIFY2(catalog.matches(registry, &error), qPrintable(error));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry, a2ui::SurfaceValidator(catalog.multiplicity));
        a2ui::WorkspaceController controller(&renderer);
        const QByteArray first = R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Row","children":["input","legacy"]},{"id":"input","type":"InspectionInput"},{"id":"legacy","type":"LegacyInspectionPanel"}]})";
        QVERIFY(controller.apply(first, "example").applied);
        QPointer<QLineEdit> input(qobject_cast<QLineEdit *>(node(&host, "input")));
        QPointer<QWidget> legacy(node(&host, "legacy"));
        QVERIFY(input);
        QVERIFY(legacy);
        input->setText("new draft");
        legacy->findChild<QLineEdit *>("legacyInput")->setText("legacy draft");
        QByteArray moved = first;
        moved.replace("Row","Column");
        moved.replace(R"("input","legacy")", R"("legacy","input")");
        QVERIFY(controller.apply(moved, "reordered").applied);
        QCOMPARE(node(&host, "input"), input.data());
        QCOMPARE(node(&host, "legacy"), legacy.data());
        QCOMPARE(input->text(), QStringLiteral("new draft"));
        QCOMPARE(legacy->findChild<QLineEdit *>("legacyInput")->text(), QStringLiteral("legacy draft"));
        const QByteArray invalid = R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Column","children":["legacy","other"]},{"id":"legacy","type":"LegacyInspectionPanel"},{"id":"other","type":"LegacyInspectionPanel"}]})";
        QVERIFY(!controller.apply(invalid, "invalid").applied);
        QVERIFY(input && legacy);
        QVERIFY(controller.apply(read("shared/layout-presets/empty.json"), "empty").applied);
        QVERIFY(!input && !legacy);
    }

    void rejectsStaleAndFailedSurfaceSubmissions()
    {
        QWidget host;
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerLocalToolWidgets(registry, nullptr));
        QMap<QString, bool> types{{"Clock", true}, {"NotePad", true}};
        a2ui::SurfaceRenderer renderer(&host, &registry, a2ui::SurfaceValidator(types));
        a2ui::WorkspaceController workspace(&renderer);
        const QByteArray first = read("shared/layout-presets/local_tools.json");
        const QByteArray empty = read("shared/layout-presets/empty.json");
        QVERIFY(workspace.apply(first, "默认").applied);
        auto old = workspace.beginRequest();
        auto current = workspace.beginRequest();
        QVERIFY(!workspace.submit(empty, "旧请求", old).applied);
        QCOMPARE(workspace.revision(), quint64(1));
        QVERIFY(workspace.submit(empty, "导入", current).applied);
        QCOMPARE(workspace.revision(), quint64(2));
        QVERIFY(!workspace.submit(first, "迟到", current).applied);
        QVERIFY(!workspace.apply(read("shared/layout-presets/monitoring.json"), "禁用").applied);
        QCOMPARE(workspace.revision(), quint64(2));
        QCOMPARE(workspace.source(), QStringLiteral("导入"));
    }

    void monitoringSelectionReorderAndConfirmedVersion()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(read("shared/layout-presets/monitoring.json")).applied);
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, snapshot(1, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QCOMPARE(service.context()->point(), QStringLiteral("a"));
        auto *points = node(&host, "point-list")->findChild<QListWidget *>();
        QVERIFY(points);
        points->setCurrentRow(1);
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QCOMPARE(server.count("POST "), 0);
        QPointer<QWidget> trend(node(&host, "trend"));
        QVERIFY(trend);
        auto *metric = trend->findChild<QComboBox *>();
        QVERIFY(metric);
        metric->setCurrentIndex(1);
        // Reconcile the same instances into new containers and preserve metric selection.
        QJsonObject target = QJsonDocument::fromJson(read("shared/layout-presets/monitoring.json")).object();
        QJsonArray nodes = target.value("nodes").toArray();
        QJsonObject root = nodes.first().toObject();
        root["children"] = QJsonArray{"trend", "row-1", "row-3"};
        nodes[0] = root;
        target["nodes"] = nodes;
        QVERIFY(renderer.apply(QJsonDocument(target).toJson()).applied);
        QCOMPARE(node(&host, "trend"), trend.data());
        QCOMPARE(metric->currentIndex(), 1);
        QTRY_COMPARE(server.count("GET "), 2);
        auto *detail = node(&host, "alarm-detail");
        QVERIFY(detail);
        auto *confirm = detail->findChild<QPushButton *>();
        QVERIFY(confirm->isEnabled());
        confirm->click();
        QTRY_COMPARE(server.count("POST "), 1);
        QVERIFY(!confirm->isEnabled());
        QVERIFY(server.reply(server.index("POST "), snapshot(3, true)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 3);
        QVERIFY(server.reply(1, snapshot(2, false)));
        QTest::qWait(100);
        QCOMPARE(service.snapshot().value("revision").toInt(), 3);
        QVERIFY(service.snapshot().value("alarms").toArray().first().toObject().value("acknowledged").toBool());
        QVERIFY(!confirm->isEnabled());

        QVERIFY(renderer.apply(read("shared/layout-presets/empty.json")).applied);
        QVERIFY(trend.isNull());
        const int reads = server.count("GET ");
        QTest::qWait(2200);
        QCOMPARE(server.count("GET "), reads);
    }

    void monitoringHandlesRestartAndMalformedReply()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        auto *consumer = new QObject;
        service.subscribe(consumer);
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, snapshot(100, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 100);
        service.acknowledge("1");
        QTRY_COMPARE(server.count("POST "), 1);
        QVERIFY(server.requests.at(server.index("POST ")).bytes.contains("instance-one"));
        QTRY_COMPARE(server.count("GET "), 2);
        QVERIFY(server.reply(2, snapshot(1, false, 20, "instance-two")));
        QTRY_COMPARE(service.snapshot().value("instanceId").toString(), QStringLiteral("instance-two"));
        QCOMPARE(service.snapshot().value("revision").toInt(), 1);
        QVERIFY(server.reply(1, snapshot(101, true)));
        QTest::qWait(100);
        QCOMPARE(service.snapshot().value("instanceId").toString(), QStringLiteral("instance-two"));
        QTRY_COMPARE(server.count("GET "), 3);
        QVERIFY(server.reply(3, R"({"instanceId":"instance-two","revision":1000,"points":[],"alarms":[]})"));
        QTRY_VERIFY(service.status().contains(QStringLiteral("失败")));
        QCOMPARE(service.snapshot().value("revision").toInt(), 1);
        delete consumer;
        const int reads = server.count("GET ");
        QTest::qWait(2200);
        QCOMPARE(server.count("GET "), reads);
    }

    void realCardsAndControlsRemainReachable()
    {
        QVERIFY(a2ui::applyHostTheme(qApp).loaded);
        a2ui::WidgetRegistry registry;
        a2ui::MonitoringService monitoring(QUrl("http://127.0.0.1:1"));
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &monitoring, nullptr));
        QVERIFY(a2ui::registerCalculationWidgets(registry, nullptr, nullptr));
        QVERIFY(a2ui::registerLocalToolWidgets(registry, nullptr));
        a2ui::HostShell shell(registry);
        for (const QString &preset : {QStringLiteral("shared/layout-presets/mixed.json"),
                  QStringLiteral("shared/layout-presets/monitoring.json"),
                  QStringLiteral("shared/layout-presets/legacy.json"),
                  QStringLiteral("shared/layout-presets/empty.json"),
                  QStringLiteral("shared/fixtures/surface-spec/valid/sidebar.json"),
                  QStringLiteral("shared/fixtures/surface-spec/valid/nested-2x2.json")}) {
            QVERIFY(shell.applySurface(read(preset)).applied);
            for (const QSize &size : {QSize(900, 700), QSize(1280, 800)}) {
                shell.resize(size);
                shell.show();
                QCoreApplication::processEvents();
                QVERIFY(!shell.promptInput()->geometry().intersects(shell.composeButton()->geometry()));
                QList<QRect> cards;
                for (QWidget *card : shell.surfaceHost()->findChildren<QWidget *>(QStringLiteral("businessCard"))) {
                    const QRect bounds(card->mapTo(shell.surfaceHost(), QPoint()), card->size());
                    QVERIFY(bounds.isValid());
                    for (const QRect &previous : cards) QVERIFY(!previous.intersects(bounds));
                    cards.append(bounds);
                    QList<QRect> controls;
                    for (QWidget *control : card->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
                        if (control->isHidden() || control->isWindow()) continue;
                        const QRect area = control->geometry();
                        QVERIFY2(card->rect().contains(area), qPrintable(preset + " " + control->objectName()));
                        for (const QRect &previous : controls)
                            QVERIFY2(!previous.intersects(area), qPrintable(preset + " " + control->objectName()));
                        controls.append(area);
                    }
                    shell.surfaceScrollArea()->ensureWidgetVisible(card);
                    QCoreApplication::processEvents();
                    QVERIFY(shell.surfaceScrollArea()->viewport()->rect().intersects(
                        QRect(card->mapTo(shell.surfaceScrollArea()->viewport(), QPoint()), card->size())));
                }
            }
        }
    }

    void concurrentWorkspacesKeepBusinessWidgetsResponsive()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        qApp->setProperty("a2ui.compositionApiTimeoutMs", 8000);
        a2ui::CalculationService calculationA({server.baseUrl(), 3000});
        a2ui::CalculationService calculationB({server.baseUrl(), 3000});
        a2ui::MonitoringService monitoringA(server.baseUrl());
        a2ui::MonitoringService monitoringB(server.baseUrl());
        a2ui::WidgetRegistry registryA, registryB;
        QVERIFY(a2ui::registerCalculationWidgets(registryA, &calculationA, nullptr));
        QVERIFY(a2ui::registerCalculationWidgets(registryB, &calculationB, nullptr));
        QVERIFY(a2ui::registerMonitoringWidgets(registryA, &monitoringA, nullptr));
        QVERIFY(a2ui::registerMonitoringWidgets(registryB, &monitoringB, nullptr));
        QVERIFY(a2ui::registerLocalToolWidgets(registryA, nullptr));
        QVERIFY(a2ui::registerLocalToolWidgets(registryB, nullptr));
        a2ui::HostShell first(registryA), second(registryB);
        const QByteArray initial = R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Column","children":["calc","clock","note","overview"]},{"id":"calc","type":"Calculator"},{"id":"clock","type":"Clock"},{"id":"note","type":"NotePad"},{"id":"overview","type":"EnvironmentOverview"}]})";
        QVERIFY(first.applySurface(initial).applied);
        QVERIFY(second.applySurface(initial).applied);
        auto *calcA = qobject_cast<a2ui::Calculator *>(node(first.surfaceHost(), "calc"));
        auto *calcB = qobject_cast<a2ui::Calculator *>(node(second.surfaceHost(), "calc"));
        auto *noteA = qobject_cast<a2ui::NotePad *>(node(first.surfaceHost(), "note"));
        auto *noteB = qobject_cast<a2ui::NotePad *>(node(second.surfaceHost(), "note"));
        auto *clock = qobject_cast<a2ui::Clock *>(node(first.surfaceHost(), "clock"));
        QVERIFY(calcA && calcB && noteA && noteB && clock);
        QVERIFY(calcA != calcB && noteA != noteB);
        QSignalSpy ticks(clock->findChild<QTimer *>(), &QTimer::timeout);

        first.promptInput()->setText("workspace-a");
        second.promptInput()->setText("workspace-b");
        first.composeButton()->click();
        second.composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 2);
        QVERIFY(!first.composeButton()->isEnabled() && !second.composeButton()->isEnabled());
        const int requestA = server.index("POST /compose ", "workspace-a");
        const int requestB = server.index("POST /compose ", "workspace-b");
        QVERIFY(requestA >= 0 && requestB >= 0);

        noteA->setText("draft A");
        noteB->setText("draft B");
        calcA->setInputText("1+2");
        calcA->pressButton("=");
        calcB->setInputText("8+9");
        QTRY_COMPARE(server.count("POST /api/calculations "), 1);
        QVERIFY(server.reply(server.index("POST /api/calculations "),
            R"({"id":"record-1","expression":"1+2","result":3,"note":"","createdAt":"2026-01-01T00:00:00Z","updatedAt":"2026-01-01T00:00:00Z"})",
            "201 Created"));
        QTRY_VERIFY(calcA->statusText().contains(QStringLiteral("已持久化")));
        int fetched = 0;
        connect(&calculationB, &a2ui::CalculationService::summaryFetched, &second,
                [&fetched]() { ++fetched; });
        QVERIFY(calculationB.fetchSummary());
        QTRY_COMPARE(server.count("GET /api/calculations/summary "), 1);
        QVERIFY(server.reply(server.index("GET /api/calculations/summary "), R"({"count":0,"latest":null})"));
        QTRY_COMPARE(fetched, 1);
        QTRY_COMPARE(server.count("GET /api/monitoring/snapshot "), 2);
        for (int i = 0; i < server.requests.size(); ++i)
            if (server.requests.at(i).bytes.startsWith("GET /api/monitoring/snapshot "))
                QVERIFY(server.reply(i, snapshot(1, false)));
        QTRY_COMPARE(monitoringA.snapshot().value("revision").toInt(), 1);
        QTRY_COMPARE(monitoringB.snapshot().value("revision").toInt(), 1);
        QTRY_VERIFY(ticks.count() > 0);
        QVERIFY(!first.composeButton()->isEnabled());

        QVERIFY(server.reply(requestB, R"({"error":{"code":"composition_overloaded","message":"busy","diagnostics":["busy"],"retryable":true}})", "429 Too Many Requests"));
        QTRY_VERIFY(second.composeButton()->isEnabled());
        QVERIFY(second.statusSummary()->text().contains(QStringLiteral("繁忙")));
        QVERIFY(second.importButton()->isEnabled() && second.exportButton()->isEnabled());
        QCOMPARE(node(second.surfaceHost(), "calc"), static_cast<QWidget *>(calcB));
        second.promptInput()->setText("workspace-b-retry");
        second.composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose "), 3);
        QByteArray targetB(initial);
        targetB.replace("Column", "Row");
        QVERIFY(server.reply(server.index("POST /compose ", "workspace-b-retry"), "{\"surface\":" + targetB + "}"));
        QTRY_COMPARE(second.progressLabel()->text(), QStringLiteral("编排成功"));
        QVERIFY(second.currentSurfaceJson().contains("\"type\":\"Row\""));
        QVERIFY(!first.composeButton()->isEnabled());

        QByteArray targetA(initial);
        targetA.replace(R"("calc","clock","note","overview")", R"("note","overview","clock","calc")");
        QVERIFY(server.reply(requestA, "{\"surface\":" + targetA + "}"));
        QTRY_COMPARE(first.progressLabel()->text(), QStringLiteral("编排成功"));
        QCOMPARE(node(first.surfaceHost(), "calc"), static_cast<QWidget *>(calcA));
        QCOMPARE(node(second.surfaceHost(), "calc"), static_cast<QWidget *>(calcB));
        QCOMPARE(calcA->inputText(), QStringLiteral("3"));
        QCOMPARE(calcB->inputText(), QStringLiteral("8+9"));
        QCOMPARE(noteA->text(), QStringLiteral("draft A"));
        QCOMPARE(noteB->text(), QStringLiteral("draft B"));
        QVERIFY(first.currentSurfaceJson() != second.currentSurfaceJson());
        qApp->setProperty("a2ui.compositionApiBaseUrl", QVariant());
        qApp->setProperty("a2ui.compositionApiTimeoutMs", QVariant());
    }

    void failedStagingReleasesMonitoringConsumers()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QVERIFY(registry.registerFactory("Clock", [](QWidget *) -> QWidget * { return nullptr; }));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(read("shared/layout-presets/empty.json")).applied);
        QVERIFY(!renderer.apply(QByteArrayLiteral(
            R"({"version":"0.1","surfaceId":"main","root":"r","nodes":[{"id":"r","type":"Column","children":["monitor","failure"]},{"id":"monitor","type":"EnvironmentOverview"},{"id":"failure","type":"Clock"}]})")).applied);
        QTest::qWait(100);
        QCOMPARE(server.count("GET "), 0);
    }
};

QTEST_MAIN(WidgetModulesTest)
#include "test_widget_modules.moc"
