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
#include <QCheckBox>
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

QDateTime moment(int seconds)
{
    return QDateTime::fromString(QStringLiteral("2026-01-01T00:00:00Z"), Qt::ISODate).addSecs(seconds);
}

QJsonObject sample(double temperature, double humidity, const QDateTime &time)
{
    return QJsonObject{{"temperature", temperature}, {"humidity", humidity},
        {"observedAt", time.toUTC().toString(Qt::ISODate)}};
}

QJsonObject alarm(const QString &id, const QString &pointId, const QString &metric,
                  const QString &direction, double temperature, double humidity,
                  const QDateTime &trigger, bool acknowledged = false,
                  const QDateTime &recovered = QDateTime())
{
    const double threshold = metric == QStringLiteral("temperature")
        ? (direction == QStringLiteral("high") ? 30 : 18)
        : (direction == QStringLiteral("high") ? 75 : 40);
    QJsonObject row{{"id", id}, {"pointId", pointId}, {"metric", metric},
        {"direction", direction}, {"threshold", threshold}, {"temperature", temperature},
        {"humidity", humidity}, {"observedAt", trigger.toUTC().toString(Qt::ISODate)},
        {"acknowledged", acknowledged},
        {"recoveredAt", recovered.isValid() ? QJsonValue(recovered.toUTC().toString(Qt::ISODate)) : QJsonValue(QJsonValue::Null)}};
    return row;
}

QJsonObject point(const QString &id, const QString &name, const QJsonArray &samples)
{
    const QJsonObject last = samples.last().toObject();
    return QJsonObject{{"id", id}, {"name", name}, {"temperature", last.value("temperature")},
        {"humidity", last.value("humidity")}, {"observedAt", last.value("observedAt")},
        {"trend", samples}};
}

QByteArray customSnapshot(int revision, const QJsonArray &points, const QJsonArray &alarms,
                          const QString &instanceId = QStringLiteral("instance-one"))
{
    const QString observed = points.first().toObject().value("observedAt").toString();
    return QJsonDocument(QJsonObject{{"instanceId", instanceId}, {"revision", revision},
        {"observedAt", observed},
        {"thresholds", QJsonObject{{"temperature", QJsonObject{{"low", 18}, {"high", 30}}},
                                   {"humidity", QJsonObject{{"low", 40}, {"high", 75}}}}},
        {"points", points}, {"alarms", alarms}}).toJson();
}

QByteArray snapshot(int revision, bool confirmed, int temperature = 35,
                    const QString &instanceId = QStringLiteral("instance-one"))
{
    const QDateTime observed = moment(0);
    const QJsonObject a = sample(temperature, 60, observed);
    const QJsonObject b = sample(20, 50, observed);
    const QJsonObject row = alarm(QStringLiteral("1"), QStringLiteral("a"), QStringLiteral("temperature"),
        temperature >= 30 ? QStringLiteral("high") : QStringLiteral("low"), temperature, 60, observed, confirmed);
    return customSnapshot(revision, QJsonArray{point("a", "A", QJsonArray{a}),
                                               point("b", "B", QJsonArray{b})},
                          QJsonArray{row}, instanceId);
}

QPushButton *findButton(QWidget *root, const QString &objectName, const char *property,
                        const QString &value)
{
    for (QPushButton *button : root->findChildren<QPushButton *>(objectName))
        if (button->property(property).toString() == value) return button;
    return nullptr;
}
QByteArray richSnapshot(int revision, bool acknowledgedA = true, bool acknowledgedB = false,
                        bool includeA = true, bool includeB = true)
{
    const QDateTime t0 = moment(0), t1 = moment(1), t2 = moment(2);
    const QJsonArray a{sample(35, 60, t0), sample(34, 60, t1), sample(33, 60, t2)};
    const QJsonArray b{sample(25, 82.6, t0), sample(25, 80, t1), sample(25, 68.3, t2)};
    QJsonArray alarms;
    if (includeB) alarms.append(alarm("2", "b", "humidity", "high", 25, 82.6, t0, acknowledgedB, t2));
    if (includeA) alarms.append(alarm("1", "a", "temperature", "high", 35, 60, t0, acknowledgedA));
    return customSnapshot(revision, QJsonArray{point("a", "A", a), point("b", "B", b)}, alarms);
}

QByteArray activeSnapshot(int revision, bool acknowledgedA = false, bool acknowledgedB = false)
{
    const QDateTime t0 = moment(0), t1 = moment(1);
    const QJsonArray a{sample(35, 60, t0), sample(35, 60, t1)};
    const QJsonArray b{sample(20, 80, t0), sample(20, 80, t1)};
    return customSnapshot(revision, QJsonArray{point("a", "A", a), point("b", "B", b)},
        QJsonArray{alarm("2", "b", "humidity", "high", 20, 80, t0, acknowledgedB),
                   alarm("1", "a", "temperature", "high", 35, 60, t0, acknowledgedA)});
}

QByteArray historySnapshot(int revision, int extra = 0)
{
    const QDateTime observed = moment(600);
    const QJsonArray points{point("a", "A", QJsonArray{sample(25, 60, observed)}),
                            point("b", "B", QJsonArray{sample(20, 50, observed)})};
    QJsonArray alarms;
    for (int index = 0; index < extra; ++index) {
        const QDateTime trigger = observed.addSecs(-2 - index * 2);
        alarms.append(alarm(QStringLiteral("n%1").arg(index + 1), "a", "humidity", "high",
                            25, 82.6, trigger, true, trigger.addSecs(1)));
    }
    for (int index = 0; index < 30; ++index) {
        const QDateTime trigger = observed.addSecs(-200 - index * 2);
        alarms.append(alarm(QString::number(index + 1), "a", "humidity", "high",
                            25, 82.6, trigger, index != 0, trigger.addSecs(1)));
    }
    return customSnapshot(revision, points, alarms);
}

QByteArray outOfWindowSnapshot(int revision)
{
    const QDateTime observed = moment(60);
    QJsonArray trend;
    for (int index = 1; index <= 60; ++index)
        trend.append(sample(35, 60, moment(index)));
    const QJsonArray points{point("a", "A", trend), point("b", "B", QJsonArray{sample(20, 50, observed)})};
    return customSnapshot(revision, points,
        QJsonArray{alarm("1", "a", "temperature", "high", 35, 60, moment(0))});
}

QByteArray exactThresholdSnapshot(int revision)
{
    const QDateTime t0 = moment(0), t1 = moment(1);
    const QJsonArray a{sample(25, 75, t0), sample(25, 70, t1)};
    return customSnapshot(revision, QJsonArray{point("a", "A", a)},
        QJsonArray{alarm("1", "a", "humidity", "high", 25, 75, t0, false, t1)});
}

QPushButton *findMetricButton(QWidget *root, const QString &pointId, const QString &metric)
{
    for (QPushButton *button : root->findChildren<QPushButton *>(QStringLiteral("pointMetric")))
        if (button->property("pointId").toString() == pointId
            && button->property("metric").toString() == metric) return button;
    return nullptr;
}

QListWidgetItem *alarmItem(QListWidget *list, const QString &id)
{
    for (int index = 0; index < list->count(); ++index)
        if (list->item(index)->data(Qt::UserRole).toString() == id) return list->item(index);
    return nullptr;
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
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QWidget *pointList = node(&host, "point-list");
        QVERIFY(pointList);
        QPushButton *selectB = findButton(pointList, QStringLiteral("pointSelect"), "pointId", QStringLiteral("b"));
        QVERIFY(selectB);
        selectB->click();
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QVERIFY(service.context()->alarm().isEmpty());
        QCOMPARE(server.count("GET "), 1);
        QCOMPARE(server.count("POST "), 0);
        QWidget *detail = node(&host, "alarm-detail");
        QVERIFY(detail);
        QPushButton *confirm = detail->findChild<QPushButton *>();
        QVERIFY(confirm);
        QVERIFY(!confirm->isEnabled());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("暂无")));
        QPushButton *selectA = findButton(pointList, QStringLiteral("pointSelect"), "pointId", QStringLiteral("a"));
        QVERIFY(selectA);
        selectA->click();
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QVERIFY(confirm->isEnabled());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("alarmBasis"))->text().contains(QStringLiteral("超过上限 5.0 °C")));
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("alarmRecovery"))->text().contains(QStringLiteral("持续异常")));
        QCOMPARE(detail->findChild<QLabel *>(QStringLiteral("alarmAcknowledgement"))->text(),
                 QStringLiteral("确认状态：待确认"));
        QPointer<QWidget> trend(node(&host, "trend"));
        QVERIFY(trend);
        auto *metric = trend->findChild<QComboBox *>(QStringLiteral("trendMetric"));
        QVERIFY(metric);
        metric->setCurrentIndex(1);
        QCOMPARE(service.trendMetric(trend), QStringLiteral("humidity"));
        QCOMPARE(service.context()->metric(), QStringLiteral("temperature"));
        QJsonObject target = QJsonDocument::fromJson(read("shared/layout-presets/monitoring.json")).object();
        QJsonArray nodes = target.value("nodes").toArray();
        QJsonObject root = nodes.first().toObject();
        root["children"] = QJsonArray{"trend", "row-1", "row-3"};
        nodes[0] = root;
        target["nodes"] = nodes;
        QVERIFY(renderer.apply(QJsonDocument(target).toJson()).applied);
        QCOMPARE(node(&host, "trend"), trend.data());
        QCOMPARE(metric->currentIndex(), 1);
        confirm->click();
        QTRY_COMPARE(server.count("POST "), 1);
        QVERIFY(!confirm->isEnabled());
        QVERIFY(service.isConfirming(QStringLiteral("1")));
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("alarmAcknowledgement"))->text().contains(QStringLiteral("确认中")));
        QVERIFY(server.reply(server.index("POST "), snapshot(3, true)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 3);
        QVERIFY(service.snapshot().value("alarms").toArray().first().toObject().value("acknowledged").toBool());
        QTRY_VERIFY(server.count("GET ") >= 2);
        int older = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                older = index;
                break;
            }
        QVERIFY(older >= 0);
        QVERIFY(server.reply(older, snapshot(2, false)));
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
        int postIndex = -1;
        for (int index = server.requests.size() - 1; index >= 0; --index)
            if (server.requests.at(index).bytes.startsWith("POST ")) { postIndex = index; break; }
        QVERIFY(postIndex >= 0);
        QVERIFY(server.requests.at(postIndex).bytes.contains("instance-one"));
        QTRY_VERIFY(server.count("GET ") >= 2);
        int secondGet = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                secondGet = index;
                break;
            }
        QVERIFY(secondGet >= 0);
        QVERIFY(server.reply(secondGet, snapshot(1, false, 35, QStringLiteral("instance-two"))));
        QTRY_COMPARE(service.snapshot().value("instanceId").toString(), QStringLiteral("instance-two"));
        QCOMPARE(service.snapshot().value("revision").toInt(), 1);
        QVERIFY(!service.isConfirming(QStringLiteral("1")));
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QVERIFY(server.reply(postIndex, snapshot(101, true)));
        QTest::qWait(100);
        QCOMPARE(service.snapshot().value("instanceId").toString(), QStringLiteral("instance-two"));
        QTRY_VERIFY(server.count("GET ") >= 3);
        int thirdGet = -1;
        seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 2) {
                thirdGet = index;
                break;
            }
        QVERIFY(thirdGet >= 0);
        QVERIFY(server.reply(thirdGet, R"({"instanceId":"instance-two","revision":1000,"points":[],"alarms":[]})"));
        QTRY_VERIFY(service.status().contains(QStringLiteral("失败")));
        QCOMPARE(service.snapshot().value("revision").toInt(), 1);
        delete consumer;
        const int reads = server.count("GET ");
        QTest::qWait(2200);
        QCOMPARE(server.count("GET "), reads);
    }

    void monitoringRejectsInvalidSnapshots()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        auto *consumer = new QObject;
        service.subscribe(consumer);
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, snapshot(1, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        const QJsonObject base = QJsonDocument::fromJson(snapshot(2, true)).object();
        const auto reject = [&service, &server](const QJsonObject &invalid, const char *label) {
            const int posts = server.count("POST ");
            service.acknowledge(QStringLiteral("1"));
            QTRY_COMPARE(server.count("POST "), posts + 1);
            int index = -1;
            for (int i = server.requests.size() - 1; i >= 0; --i)
                if (server.requests.at(i).bytes.startsWith("POST ")) { index = i; break; }
            QVERIFY(index >= 0);
            QVERIFY(server.reply(index, QJsonDocument(invalid).toJson()));
            QTRY_VERIFY2(!service.isConfirming(QStringLiteral("1")), label);
            QTRY_VERIFY2(service.status().contains(QStringLiteral("确认失败")), label);
            QCOMPARE(service.snapshot().value("revision").toInt(), 1);
            QVERIFY(!service.snapshot().value("alarms").toArray().first().toObject().value("acknowledged").toBool());
        };
        QJsonObject missing = base;
        missing.remove(QStringLiteral("thresholds"));
        reject(missing, "thresholds");
        QJsonObject direction = base;
        {
            QJsonArray alarms = direction.value("alarms").toArray();
            QJsonObject first = alarms.first().toObject();
            first["direction"] = QStringLiteral("low");
            alarms[0] = first;
            direction["alarms"] = alarms;
        }
        reject(direction, "direction");
        QJsonObject recovered = base;
        {
            QJsonArray alarms = recovered.value("alarms").toArray();
            QJsonObject first = alarms.first().toObject();
            first["recoveredAt"] = first.value("observedAt");
            alarms[0] = first;
            recovered["alarms"] = alarms;
        }
        reject(recovered, "recovery");
        QJsonObject duplicate = base;
        {
            QJsonArray alarms = duplicate.value("alarms").toArray();
            QJsonObject copy = alarms.first().toObject();
            copy["id"] = QStringLiteral("2");
            alarms.append(copy);
            duplicate["alarms"] = alarms;
        }
        reject(duplicate, "duplicate active");
        QJsonObject mismatch = base;
        {
            QJsonArray points = mismatch.value("points").toArray();
            QJsonObject first = points.first().toObject();
            first["temperature"] = 36;
            QJsonArray trend = first.value("trend").toArray();
            QJsonObject firstSample = trend.first().toObject();
            firstSample["temperature"] = 36;
            trend[0] = firstSample;
            first["trend"] = trend;
            points[0] = first;
            mismatch["points"] = points;
        }
        reject(mismatch, "trigger sample");
        QTRY_VERIFY(server.count("GET ") >= 2);
        int secondGet = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                secondGet = index;
                break;
            }
        QVERIFY(secondGet >= 0);
        QVERIFY(server.reply(secondGet,
            R"({"instanceId":"instance-one","revision":1000,"points":[],"alarms":[]})"));
        QTRY_VERIFY(service.status().contains(QStringLiteral("查询失败")));
        QCOMPARE(service.snapshot().value("revision").toInt(), 1);
        delete consumer;
    }

    void monitoringSharedContextAndAlarmDetail()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(read("shared/layout-presets/monitoring.json")).applied);
        host.resize(900, 700);
        host.show();
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, richSnapshot(1)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QCOMPARE(service.context()->point(), QStringLiteral("a"));
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QWidget *overview = node(&host, "overview");
        QWidget *pointList = node(&host, "point-list");
        QVERIFY(overview);
        QVERIFY(pointList);
        QPushButton *temperatureTile = findButton(overview, QStringLiteral("temperature"), "metric",
                                                  QStringLiteral("temperature"));
        QPushButton *humidityTile = findButton(overview, QStringLiteral("humidity"), "metric",
                                               QStringLiteral("humidity"));
        QVERIFY(temperatureTile && humidityTile);
        QVERIFY(temperatureTile->isEnabled());
        QVERIFY(temperatureTile->text().contains(QStringLiteral("越限")));
        QVERIFY(humidityTile->text().contains(QStringLiteral("正常")));
        QVERIFY(overview->findChild<QLabel *>(QStringLiteral("alarmCount"))->text().contains(
            QStringLiteral("当前点待确认告警 0 条")));
        QApplication::setActiveWindow(&host);
        temperatureTile->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(temperatureTile->hasFocus());
        QTest::keyClick(temperatureTile, Qt::Key_Space);
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QCOMPARE(server.count("GET "), 1);
        QLabel *pendingB = nullptr;
        for (QLabel *label : pointList->findChildren<QLabel *>(QStringLiteral("pointPending")))
            if (label->property("pointId").toString() == QStringLiteral("b")) pendingB = label;
        QVERIFY(pendingB);
        QVERIFY(pendingB->text().contains(QStringLiteral("待确认 1")));
        QPushButton *temperatureA = findMetricButton(pointList, QStringLiteral("a"),
                                                     QStringLiteral("temperature"));
        QVERIFY(temperatureA && temperatureA->isEnabled());
        temperatureA->click();
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QCOMPARE(server.count("GET "), 1);
        QCOMPARE(server.count("POST "), 0);
        QWidget *alarmList = node(&host, "alarm-list");
        QVERIFY(alarmList);
        auto *rows = alarmList->findChild<QListWidget *>(QStringLiteral("alarmRows"));
        auto *scope = alarmList->findChild<QComboBox *>(QStringLiteral("alarmScope"));
        auto *unacked = alarmList->findChild<QCheckBox *>(QStringLiteral("alarmUnackedOnly"));
        QVERIFY(rows && scope && unacked);
        QCOMPARE(rows->count(), 1);
        QVERIFY(rows->item(0)->text().contains(QStringLiteral("高温")));
        scope->setCurrentIndex(1);
        QCOMPARE(rows->count(), 2);
        rows->setCurrentItem(alarmItem(rows, QStringLiteral("2")));
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QCOMPARE(service.context()->alarm(), QStringLiteral("2"));
        QCOMPARE(service.context()->metric(), QStringLiteral("humidity"));
        QCOMPARE(server.count("GET "), 1);
        QCOMPARE(server.count("POST "), 0);
        QPointer<QWidget> trend(node(&host, "trend"));
        QVERIFY(trend);
        auto *trendMetric = trend->findChild<QComboBox *>(QStringLiteral("trendMetric"));
        QVERIFY(trendMetric);
        QCOMPARE(trendMetric->currentIndex(), 1);
        QCOMPARE(service.trendMetric(trend), QStringLiteral("humidity"));
        QWidget *detail = node(&host, "alarm-detail");
        QVERIFY(detail);
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("告警 2")));
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("alarmBasis"))->text().contains(
            QStringLiteral("超过上限 7.6 个百分点")));
        QCOMPARE(detail->findChild<QLabel *>(QStringLiteral("alarmCurrent"))->text(),
                 QStringLiteral("当前读数 68.3% · 正常"));
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("alarmRecovery"))->text().contains(QStringLiteral("已恢复")));
        QCOMPARE(detail->findChild<QLabel *>(QStringLiteral("alarmAcknowledgement"))->text(),
                 QStringLiteral("确认状态：待确认"));
        QVERIFY(overview->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("B")));
        QVERIFY(humidityTile->text().contains(QStringLiteral("选中事件 82.6%")));
        QVERIFY(humidityTile->text().contains(QStringLiteral("已恢复")));
        QVERIFY(overview->findChild<QLabel *>(QStringLiteral("alarmCount"))->text().contains(
            QStringLiteral("当前点待确认告警 1 条")));
        QVERIFY(alarmItem(rows, QStringLiteral("2")));
        QVERIFY(alarmItem(rows, QStringLiteral("2"))->text().contains(QStringLiteral("高湿")));
        QVERIFY(alarmItem(rows, QStringLiteral("2"))->text().contains(QStringLiteral("已恢复")));
        QCOMPARE(rows->count(), 2);
        rows->setCurrentItem(alarmItem(rows, QStringLiteral("1")));
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QCOMPARE(service.context()->point(), QStringLiteral("a"));
        QCOMPARE(trendMetric->currentIndex(), 0);
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("告警 1")));
        unacked->setChecked(true);
        QCOMPARE(rows->count(), 1);
        QVERIFY(rows->currentItem() == nullptr);
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("告警 1")));
        QTRY_VERIFY(server.count("GET ") >= 2);
        int secondGet = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                secondGet = index;
                break;
            }
        QVERIFY(secondGet >= 0);
        QVERIFY(server.reply(secondGet, richSnapshot(2, true, false, false, true)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 2);
        QVERIFY(service.context()->alarm().isEmpty());
        QVERIFY(service.context()->evicted());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(
            QStringLiteral("超出保留范围")));
        QVERIFY(!detail->findChild<QPushButton *>()->isEnabled());
        QCOMPARE(rows->count(), 1);
    }

    void monitoringTwoTrendsAndIndependentLists()
    {
        const QByteArray surface = R"({"version":"0.1","surfaceId":"main","root":"root","nodes":[
            {"id":"root","type":"Column","children":["row-top","row-trends","row-lists"]},
            {"id":"row-top","type":"Row","children":["point-list","overview"]},
            {"id":"row-trends","type":"Row","children":["trend1","trend2"]},
            {"id":"row-lists","type":"Row","children":["alarms1","alarms2"]},
            {"id":"point-list","type":"MonitoringPointList"},
            {"id":"overview","type":"EnvironmentOverview"},
            {"id":"trend1","type":"EnvironmentTrend"},
            {"id":"trend2","type":"EnvironmentTrend"},
            {"id":"alarms1","type":"AlarmList"},
            {"id":"alarms2","type":"AlarmList"}]})";
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(surface).applied);
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, richSnapshot(1)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QWidget *trend1 = node(&host, "trend1");
        QWidget *trend2 = node(&host, "trend2");
        QWidget *alarms1 = node(&host, "alarms1");
        QWidget *alarms2 = node(&host, "alarms2");
        QVERIFY(trend1 && trend2 && alarms1 && alarms2);
        auto *combo1 = trend1->findChild<QComboBox *>(QStringLiteral("trendMetric"));
        auto *combo2 = trend2->findChild<QComboBox *>(QStringLiteral("trendMetric"));
        auto *rows1 = alarms1->findChild<QListWidget *>(QStringLiteral("alarmRows"));
        auto *rows2 = alarms2->findChild<QListWidget *>(QStringLiteral("alarmRows"));
        auto *scope1 = alarms1->findChild<QComboBox *>(QStringLiteral("alarmScope"));
        auto *scope2 = alarms2->findChild<QComboBox *>(QStringLiteral("alarmScope"));
        auto *unacked1 = alarms1->findChild<QCheckBox *>(QStringLiteral("alarmUnackedOnly"));
        auto *unacked2 = alarms2->findChild<QCheckBox *>(QStringLiteral("alarmUnackedOnly"));
        QVERIFY(combo1 && combo2 && rows1 && rows2 && scope1 && scope2 && unacked1 && unacked2);
        QCOMPARE(combo1->currentIndex(), 0);
        QCOMPARE(combo2->currentIndex(), 0);
        QPushButton *selectB = findButton(node(&host, "point-list"), QStringLiteral("pointSelect"),
                                          "pointId", QStringLiteral("b"));
        QVERIFY(selectB);
        selectB->click();
        QCOMPARE(service.context()->alarm(), QStringLiteral("2"));
        QCOMPARE(service.context()->metric(), QStringLiteral("humidity"));
        QCOMPARE(combo1->currentIndex(), 0);
        QCOMPARE(combo2->currentIndex(), 0);
        QVERIFY(trend1->findChild<QLabel *>(QStringLiteral("trendHint"))->text().contains(
            QStringLiteral("切换指标查看")));
        QVERIFY(trend2->findChild<QLabel *>(QStringLiteral("trendHint"))->text().contains(
            QStringLiteral("切换指标查看")));
        combo1->setCurrentIndex(1);
        QCOMPARE(service.trendMetric(trend1), QStringLiteral("humidity"));
        QCOMPARE(service.trendMetric(trend2), QStringLiteral("temperature"));
        QCOMPARE(combo2->currentIndex(), 0);
        QVERIFY(trend1->findChild<QWidget *>(QStringLiteral("trendChart"))->property("selectedEventInWindow").toBool());
        QVERIFY(!trend2->findChild<QWidget *>(QStringLiteral("trendChart"))->property("selectedEventInWindow").toBool());
        QVERIFY(trend1->findChild<QLabel *>(QStringLiteral("trendHint"))->text().contains(QStringLiteral("已定位")));
        QVERIFY(trend2->findChild<QLabel *>(QStringLiteral("trendHint"))->text().contains(QStringLiteral("切换指标查看")));
        QCOMPARE(rows1->count(), 1);
        QCOMPARE(rows2->count(), 1);
        scope2->setCurrentIndex(1);
        QCOMPARE(rows1->count(), 1);
        QCOMPARE(rows2->count(), 2);
        unacked1->setChecked(true);
        QCOMPARE(scope1->currentIndex(), 0);
        QCOMPARE(scope2->currentIndex(), 1);
        QVERIFY(unacked1->isChecked());
        QVERIFY(!unacked2->isChecked());
        QJsonObject target = QJsonDocument::fromJson(surface).object();
        QJsonArray nodes = target.value("nodes").toArray();
        for (int index = 0; index < nodes.size(); ++index) {
            QJsonObject nodeValue = nodes.at(index).toObject();
            if (nodeValue.value("id") == QStringLiteral("row-trends"))
                nodeValue["children"] = QJsonArray{"trend2", "trend1"};
            if (nodeValue.value("id") == QStringLiteral("row-lists"))
                nodeValue["children"] = QJsonArray{"alarms2", "alarms1"};
            nodes[index] = nodeValue;
        }
        target["nodes"] = nodes;
        QVERIFY(renderer.apply(QJsonDocument(target).toJson()).applied);
        QCOMPARE(node(&host, "trend1"), trend1);
        QCOMPARE(node(&host, "trend2"), trend2);
        QCOMPARE(node(&host, "alarms1"), alarms1);
        QCOMPARE(node(&host, "alarms2"), alarms2);
        QCOMPARE(combo1->currentIndex(), 1);
        QCOMPARE(combo2->currentIndex(), 0);
        QVERIFY(unacked1->isChecked());
        QVERIFY(!unacked2->isChecked());
        QCOMPARE(scope1->currentIndex(), 0);
        QCOMPARE(scope2->currentIndex(), 1);
        combo1->setCurrentIndex(0);
        QVERIFY(trend1->findChild<QLabel *>(QStringLiteral("trendHint"))->text().contains(
            QStringLiteral("切换指标查看")));
        QVERIFY(trend2->findChild<QLabel *>(QStringLiteral("trendHint"))->text().contains(
            QStringLiteral("切换指标查看")));
        QVERIFY(renderer.apply(read("shared/layout-presets/empty.json")).applied);
        const int reads = server.count("GET ");
        QTest::qWait(2200);
        QCOMPARE(server.count("GET "), reads);
    }

    void monitoringSingleTrendWithoutSelector()
    {
        const QByteArray surface = R"({"version":"0.1","surfaceId":"main","root":"root","nodes":[
            {"id":"root","type":"Column","children":["alarms","trend"]},
            {"id":"alarms","type":"AlarmList"},
            {"id":"trend","type":"EnvironmentTrend"}]})";
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(surface).applied);
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, richSnapshot(1)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QWidget *alarmList = node(&host, "alarms");
        QWidget *trend = node(&host, "trend");
        QVERIFY(alarmList && trend);
        auto *rows = alarmList->findChild<QListWidget *>(QStringLiteral("alarmRows"));
        auto *scope = alarmList->findChild<QComboBox *>(QStringLiteral("alarmScope"));
        auto *combo = trend->findChild<QComboBox *>(QStringLiteral("trendMetric"));
        QVERIFY(rows && scope && combo);
        QCOMPARE(rows->count(), 1);
        scope->setCurrentIndex(1);
        QCOMPARE(rows->count(), 2);
        rows->setCurrentItem(alarmItem(rows, QStringLiteral("2")));
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QCOMPARE(service.context()->alarm(), QStringLiteral("2"));
        QCOMPARE(service.context()->metric(), QStringLiteral("humidity"));
        QCOMPARE(combo->currentIndex(), 1);
        QCOMPARE(service.trendMetric(trend), QStringLiteral("humidity"));
        QVERIFY(trend->findChild<QWidget *>(QStringLiteral("trendChart"))->property("selectedEventInWindow").toBool());
        QCOMPARE(server.count("GET "), 1);
        rows->setCurrentItem(alarmItem(rows, QStringLiteral("1")));
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QCOMPARE(service.context()->metric(), QStringLiteral("temperature"));
        QCOMPARE(combo->currentIndex(), 0);
        QCOMPARE(service.trendMetric(trend), QStringLiteral("temperature"));
    }

    void monitoringTrendWindowAndLatestEvent()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(read("shared/layout-presets/monitoring.json")).applied);
        host.resize(900, 700);
        host.show();
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, snapshot(1, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QWidget *trend = node(&host, "trend");
        QVERIFY(trend);
        QWidget *chart = trend->findChild<QWidget *>(QStringLiteral("trendChart"));
        QVERIFY(chart);
        QVERIFY(chart->property("selectedEventInWindow").toBool());
        QVERIFY(chart->property("selectedEventOnLatest").toBool());
        QCOMPARE(chart->property("latestIndex").toInt(), 0);
        QCOMPARE(chart->property("thresholdHigh").toDouble(), 30.0);
        QCOMPARE(chart->property("thresholdLow").toDouble(), 18.0);
        QCOMPARE(chart->property("abnormalCount").toInt(), 1);
        QTest::mouseMove(chart, chart->rect().center());
        QTRY_VERIFY(trend->findChild<QLabel *>(QStringLiteral("trendSample"))->text().contains(
            QStringLiteral("采样")));
        QTRY_VERIFY(server.count("GET ") >= 2);
        int secondGet = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                secondGet = index;
                break;
            }
        QVERIFY(secondGet >= 0);
        QVERIFY(server.reply(secondGet, outOfWindowSnapshot(2)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 2);
        QVERIFY(!chart->property("selectedEventInWindow").toBool());
        QCOMPARE(chart->property("selectedEventIndex").toInt(), -1);
        QCOMPARE(chart->property("latestIndex").toInt(), 59);
        QCOMPARE(chart->property("abnormalCount").toInt(), 60);
        QLabel *hint = trend->findChild<QLabel *>(QStringLiteral("trendHint"));
        QVERIFY(hint);
        QCOMPARE(hint->text(), QStringLiteral("该告警已超出当前趋势范围"));
        QVERIFY(hint->isVisible());
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QWidget *detail = node(&host, "alarm-detail");
        QVERIFY(detail);
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(
            QStringLiteral("告警 1")));
    }

    void monitoringDetailOnlyAndExactThreshold()
    {
        const QByteArray detailOnly = R"({"version":"0.1","surfaceId":"main","root":"root","nodes":[
            {"id":"root","type":"AlarmDetail"}]})";
        ControlledHttpServer server;
        QVERIFY(server.listen());
        a2ui::MonitoringService service(server.baseUrl());
        a2ui::WidgetRegistry registry;
        QVERIFY(a2ui::registerMonitoringWidgets(registry, &service, nullptr));
        QWidget host;
        a2ui::SurfaceRenderer renderer(&host, &registry);
        QVERIFY(renderer.apply(detailOnly).applied);
        QTRY_COMPARE(server.count("GET "), 1);
        QVERIFY(server.reply(0, richSnapshot(1, true, false, false, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QVERIFY(service.context()->alarm().isEmpty());
        QWidget *detail = node(&host, "root");
        QVERIFY(detail);
        QPushButton *confirm = detail->findChild<QPushButton *>();
        QVERIFY(confirm && !confirm->isEnabled());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("暂无")));
        QTRY_VERIFY(server.count("GET ") >= 2);
        int secondGet = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                secondGet = index;
                break;
            }
        QVERIFY(secondGet >= 0);
        QVERIFY(server.reply(secondGet, richSnapshot(2)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 2);
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QCOMPARE(service.context()->alarm(), QStringLiteral("2"));
        QVERIFY(confirm->isEnabled());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(QStringLiteral("告警 2")));
        QTRY_VERIFY(server.count("GET ") >= 3);
        int thirdGet = -1;
        seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 2) {
                thirdGet = index;
                break;
            }
        QVERIFY(thirdGet >= 0);
        QVERIFY(server.reply(thirdGet, richSnapshot(3, true, false, false, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 3);
        QVERIFY(service.context()->evicted());
        QVERIFY(!confirm->isEnabled());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("pointLabel"))->text().contains(
            QStringLiteral("超出保留范围")));

        ControlledHttpServer exactServer;
        QVERIFY(exactServer.listen());
        a2ui::MonitoringService exact(exactServer.baseUrl());
        a2ui::WidgetRegistry exactRegistry;
        QVERIFY(a2ui::registerMonitoringWidgets(exactRegistry, &exact, nullptr));
        QWidget exactHost;
        a2ui::SurfaceRenderer exactRenderer(&exactHost, &exactRegistry);
        QVERIFY(exactRenderer.apply(detailOnly).applied);
        QTRY_COMPARE(exactServer.count("GET "), 1);
        QVERIFY(exactServer.reply(0, exactThresholdSnapshot(1)));
        QTRY_COMPARE(exact.snapshot().value("revision").toInt(), 1);
        QWidget *exactDetail = node(&exactHost, "root");
        QVERIFY(exactDetail);
        QVERIFY(exactDetail->findChild<QLabel *>(QStringLiteral("alarmBasis"))->text().contains(
            QStringLiteral("达到上限")));
        QVERIFY(exactDetail->findChild<QLabel *>(QStringLiteral("alarmBasis"))->text().contains(
            QStringLiteral("百分点")));
        QVERIFY(exactDetail->findChild<QLabel *>(QStringLiteral("alarmRecovery"))->text().contains(
            QStringLiteral("已恢复")));
    }

    void monitoringAlarmListKeepsReadingAnchor()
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
        QVERIFY(server.reply(0, historySnapshot(1)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QWidget *alarmList = node(&host, "alarm-list");
        QVERIFY(alarmList);
        auto *rows = alarmList->findChild<QListWidget *>(QStringLiteral("alarmRows"));
        QVERIFY(rows);
        QCOMPARE(rows->count(), 30);
        QScrollBar *scroll = rows->verticalScrollBar();
        scroll->setValue(scroll->maximum());
        QTest::qWait(50);
        const auto firstVisible = [rows]() -> QPair<QString, int> {
            for (int index = 0; index < rows->count(); ++index) {
                const QRect rect = rows->visualItemRect(rows->item(index));
                if (rect.bottom() >= 0)
                    return qMakePair(rows->item(index)->data(Qt::UserRole).toString(), rect.top());
            }
            return qMakePair(QString(), 0);
        };
        const QPair<QString, int> before = firstVisible();
        QVERIFY(!before.first.isEmpty());
        QTRY_VERIFY(server.count("GET ") >= 2);
        int secondGet = -1;
        int seen = 0;
        for (int index = 0; index < server.requests.size(); ++index)
            if (server.requests.at(index).bytes.startsWith("GET ") && seen++ == 1) {
                secondGet = index;
                break;
            }
        QVERIFY(secondGet >= 0);
        QVERIFY(server.reply(secondGet, historySnapshot(2, 5)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 2);
        QTest::qWait(50);
        QCOMPARE(rows->count(), 35);
        QCOMPARE(firstVisible().first, before.first);
        QCOMPARE(firstVisible().second, before.second);
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
    }

    void monitoringConfirmationLifecycle()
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
        QVERIFY(server.reply(0, activeSnapshot(1)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 1);
        QCOMPARE(service.context()->alarm(), QStringLiteral("1"));
        QWidget *detail = node(&host, "alarm-detail");
        QVERIFY(detail);
        QPushButton *confirm = detail->findChild<QPushButton *>();
        QVERIFY(confirm && confirm->isEnabled());
        confirm->click();
        QTRY_COMPARE(server.count("POST "), 1);
        QVERIFY(service.isConfirming(QStringLiteral("1")));
        QVERIFY(!confirm->isEnabled());
        QVERIFY(detail->findChild<QLabel *>(QStringLiteral("alarmAcknowledgement"))->text().contains(
            QStringLiteral("确认中")));
        QWidget *alarmList = node(&host, "alarm-list");
        auto *rows = alarmList->findChild<QListWidget *>(QStringLiteral("alarmRows"));
        auto *scope = alarmList->findChild<QComboBox *>(QStringLiteral("alarmScope"));
        QVERIFY(rows && scope);
        scope->setCurrentIndex(1);
        QTRY_COMPARE(rows->count(), 2);
        rows->setCurrentItem(alarmItem(rows, QStringLiteral("2")));
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QCOMPARE(service.context()->alarm(), QStringLiteral("2"));
        QCOMPARE(service.context()->metric(), QStringLiteral("humidity"));
        QVERIFY(server.reply(server.index("POST "), activeSnapshot(2, true, false)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 2);
        QCOMPARE(service.context()->point(), QStringLiteral("b"));
        QCOMPARE(service.context()->alarm(), QStringLiteral("2"));
        QVERIFY(service.snapshot().value("alarms").toArray().at(1).toObject().value("acknowledged").toBool());
        QVERIFY(confirm->isEnabled());
        QCOMPARE(detail->findChild<QLabel *>(QStringLiteral("alarmAcknowledgement"))->text(),
                 QStringLiteral("确认状态：待确认"));
        const int posts = server.count("POST ");
        confirm->click();
        QTRY_COMPARE(server.count("POST "), posts + 1);
        int secondPost = -1;
        for (int index = server.requests.size() - 1; index >= 0; --index)
            if (server.requests.at(index).bytes.startsWith("POST ")) { secondPost = index; break; }
        QVERIFY(secondPost >= 0);
        QVERIFY(server.reply(secondPost, R"({"error":{"code":"storage_error","message":"写入失败"}})", "503 Service Unavailable"));
        QTRY_VERIFY(service.status().contains(QStringLiteral("确认失败")));
        QVERIFY(!service.isConfirming(QStringLiteral("2")));
        QVERIFY(confirm->isEnabled());
        QCOMPARE(service.snapshot().value("revision").toInt(), 2);
        QVERIFY(!service.snapshot().value("alarms").toArray().at(0).toObject().value("acknowledged").toBool());
        confirm->click();
        QTRY_COMPARE(server.count("POST "), posts + 2);
        int thirdPost = -1;
        for (int index = server.requests.size() - 1; index >= 0; --index)
            if (server.requests.at(index).bytes.startsWith("POST ")) { thirdPost = index; break; }
        QVERIFY(thirdPost >= 0);
        QVERIFY(server.reply(thirdPost, activeSnapshot(4, true, true)));
        QTRY_COMPARE(service.snapshot().value("revision").toInt(), 4);
        QVERIFY(service.snapshot().value("alarms").toArray().at(0).toObject().value("acknowledged").toBool());
        QVERIFY(!confirm->isEnabled());
        QCOMPARE(detail->findChild<QLabel *>(QStringLiteral("alarmAcknowledgement"))->text(),
                 QStringLiteral("确认状态：已确认"));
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
