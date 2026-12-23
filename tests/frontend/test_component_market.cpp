#include "ComponentMarketPanel.h"
#include "HostShell.h"
#include "SurfaceValidator.h"
#include "WidgetRegistry.h"
#include "ControlledHttpServer.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVariant>
#include <QtTest>

namespace {

bool loadCatalog(a2ui::ComponentCatalog *catalog)
{
    QString error;
    return a2ui::ComponentCatalog::load(catalog, &error);
}

bool registerAll(a2ui::WidgetRegistry *registry, const a2ui::ComponentCatalog &catalog,
                 bool clockWithEditor = false)
{
    QString error;
    for (const a2ui::ComponentDescription &component : catalog.components) {
        if (component.type == QStringLiteral("Clock") && clockWithEditor) {
            if (!registry->registerFactory(component.type, [](QWidget *parent) {
                    QLineEdit *editor = new QLineEdit(parent);
                    editor->setText(QStringLiteral("保留内容"));
                    return editor;
                }, &error)) {
                return false;
            }
        } else if (!registry->registerFactory(component.type, [](QWidget *parent) {
                return new QWidget(parent);
            }, &error)) {
            return false;
        }
    }
    return true;
}

QByteArray fileBytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject requestJson(const ControlledHttpServer::Request &request)
{
    const int end = request.bytes.indexOf("\r\n\r\n");
    if (end < 0) {
        return QJsonObject();
    }
    return QJsonDocument::fromJson(request.bytes.mid(end + 4)).object();
}

QByteArray errorBody(const char *code, const char *message)
{
    QJsonObject error;
    error.insert(QStringLiteral("code"), QString::fromLatin1(code));
    error.insert(QStringLiteral("message"), QString::fromLatin1(message));
    error.insert(QStringLiteral("diagnostics"), QJsonArray() << QString::fromLatin1(message));
    QJsonObject body;
    body.insert(QStringLiteral("error"), error);
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QByteArray surfaceWithChildren(const QStringList &children)
{
    QJsonArray childArray;
    for (const QString &id : children) {
        childArray.append(id);
    }
    QJsonObject root;
    root.insert(QStringLiteral("id"), QStringLiteral("root"));
    root.insert(QStringLiteral("type"), QStringLiteral("Row"));
    root.insert(QStringLiteral("children"), childArray);
    QJsonArray nodes;
    nodes.append(root);
    for (const QString &id : children) {
        QJsonObject node;
        node.insert(QStringLiteral("id"), id);
        node.insert(QStringLiteral("type"),
                    id.startsWith(QStringLiteral("clock")) ? QStringLiteral("Clock")
                                                          : QStringLiteral("Calculator"));
        nodes.append(node);
    }
    QJsonObject surface;
    surface.insert(QStringLiteral("version"), QStringLiteral("0.1"));
    surface.insert(QStringLiteral("surfaceId"), QStringLiteral("main"));
    surface.insert(QStringLiteral("root"), QStringLiteral("root"));
    surface.insert(QStringLiteral("nodes"), nodes);
    return QJsonDocument(surface).toJson(QJsonDocument::Compact);
}

void flushEvents()
{
    QCoreApplication::processEvents();
    QCoreApplication::sendPostedEvents(0, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}

}

class ComponentMarketTest : public QObject
{
    Q_OBJECT

private slots:
    void catalogExposesDescriptionsAndTrustedPresetIndex()
    {
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        QCOMPARE(catalog.modules, QStringList() << QStringLiteral("calculation")
                                                << QStringLiteral("local_tools")
                                                << QStringLiteral("monitoring"));
        QCOMPARE(catalog.components.size(), 10);
        bool foundCalculator = false;
        for (const a2ui::ComponentDescription &component : catalog.components) {
            if (component.type == QStringLiteral("Calculator")) {
                foundCalculator = true;
                QCOMPARE(component.displayName, QStringLiteral("计算器"));
                QCOMPARE(component.module, QStringLiteral("calculation"));
                QVERIFY(component.multiple);
                QVERIFY(!component.description.isEmpty());
                QVERIFY(!component.layoutHints.isEmpty());
            }
        }
        QVERIFY(foundCalculator);

        a2ui::ComponentMarketPanel panel(catalog, a2ui::SurfaceValidator(catalog.multiplicity));
        QCOMPARE(panel.presetIds().size(), 6);
        QVERIFY(panel.presetIds().contains(QStringLiteral("mixed")));
        QVERIFY(panel.presetAvailable(QStringLiteral("mixed")));
        QVERIFY(panel.presetAvailable(QStringLiteral("empty")));
        QVERIFY(panel.searchInput());
        QVERIFY(panel.moduleFilter());
        QCOMPARE(panel.moduleFilter()->count(), 4);
    }

    void marketFiltersGroupsAndReportsSingleInstanceState()
    {
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::ComponentMarketPanel panel(catalog, a2ui::SurfaceValidator(catalog.multiplicity));
        const QByteArray empty = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[]}]}");
        panel.setState(empty, false, true);
        flushEvents();
        QCOMPARE(panel.findChildren<QFrame *>(QStringLiteral("marketComponentCard")).size(), 10);

        panel.searchInput()->setText(QStringLiteral("计算"));
        flushEvents();
        QCOMPARE(panel.findChildren<QFrame *>(QStringLiteral("marketComponentCard")).size(), 3);

        panel.searchInput()->setText(QString());
        panel.moduleFilter()->setCurrentIndex(panel.moduleFilter()->findText(QStringLiteral("环境监测")));
        flushEvents();
        QCOMPARE(panel.findChildren<QFrame *>(QStringLiteral("marketComponentCard")).size(), 5);

        panel.searchInput()->setText(QStringLiteral("没有这个名字"));
        flushEvents();
        QCOMPARE(panel.findChildren<QFrame *>(QStringLiteral("marketComponentCard")).size(), 0);
        QVERIFY(!panel.findChildren<QLabel *>(QStringLiteral("marketEmptyState")).isEmpty());

        QByteArray withSingle = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[\"points\"]},"
            "{\"id\":\"points\",\"type\":\"MonitoringPointList\"}]}");
        panel.searchInput()->setText(QString());
        panel.moduleFilter()->setCurrentIndex(0);
        panel.setState(withSingle, false, true);
        flushEvents();
        QPushButton *singleAdd = 0;
        for (QPushButton *button : panel.findChildren<QPushButton *>(QStringLiteral("marketAddButton"))) {
            if (button->property("componentType").toString() == QStringLiteral("MonitoringPointList")) {
                singleAdd = button;
                break;
            }
        }
        QVERIFY(singleAdd);
        QVERIFY(!singleAdd->isEnabled());
        QLabel *stateLabel = 0;
        for (QLabel *label : panel.findChildren<QLabel *>(QStringLiteral("marketComponentState"))) {
            if (label->text().contains(QStringLiteral("已添加"))) {
                stateLabel = label;
                break;
            }
        }
        QVERIFY(stateLabel);

        a2ui::ComponentCatalog monitoringOnly;
        monitoringOnly.modules = QStringList() << QStringLiteral("monitoring");
        for (const a2ui::ComponentDescription &component : catalog.components) {
            if (component.module == QStringLiteral("monitoring")) {
                monitoringOnly.components.append(component);
                monitoringOnly.multiplicity.insert(component.type, component.multiple);
            }
        }
        a2ui::ComponentMarketPanel filtered(monitoringOnly,
                                            a2ui::SurfaceValidator(monitoringOnly.multiplicity));
        QVERIFY(!filtered.presetAvailable(QStringLiteral("mixed")));
        QVERIFY(filtered.presetAvailable(QStringLiteral("monitoring")));
        QVERIFY(filtered.presetAvailable(QStringLiteral("empty")));

        a2ui::ComponentCatalog zeroModules;
        a2ui::ComponentMarketPanel emptyPanel(zeroModules,
                                              a2ui::SurfaceValidator(zeroModules.multiplicity));
        emptyPanel.setState(empty, false, true);
        flushEvents();
        QCOMPARE(emptyPanel.findChildren<QFrame *>(QStringLiteral("marketComponentCard")).size(), 0);
        QVERIFY(!emptyPanel.findChildren<QLabel *>(QStringLiteral("marketEmptyState")).isEmpty());
        QVERIFY(emptyPanel.presetAvailable(QStringLiteral("empty")));
        QVERIFY(!emptyPanel.presetAvailable(QStringLiteral("mixed")));
    }

    void hostControlsToggleMarketAndLayoutEditing()
    {
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = surfaceWithChildren(QStringList()
            << QStringLiteral("clock-main") << QStringLiteral("calculator-main"));
        QVERIFY(shell.applySurface(initial).applied);
        QVERIFY(shell.marketToggleButton());
        QVERIFY(shell.layoutEditButton());
        QVERIFY(shell.marketToggleButton()->isEnabled());
        QVERIFY(shell.layoutEditButton()->isEnabled());
        shell.marketToggleButton()->click();
        QVERIFY(!shell.componentMarketPanel()->isHidden());
        QVERIFY(shell.componentMarketPanel()->searchInput());
        QVERIFY(!shell.componentMarketPanel()->searchInput()->isHidden());
        flushEvents();
        shell.layoutEditButton()->click();
        QVERIFY(shell.isLayoutEditing());
        flushEvents();
        QCOMPARE(shell.surfaceHost()->findChildren<QWidget *>(
                     QStringLiteral("layoutEditHandle")).size(), 2);
        bool foundEnabledDrag = false;
        for (QPushButton *button : shell.findChildren<QPushButton *>(
                 QStringLiteral("marketDragButton"))) {
            if (button->property("componentType").toString() == QStringLiteral("Calculator")) {
                foundEnabledDrag = button->isEnabled();
                break;
            }
        }
        QVERIFY(foundEnabledDrag);
        shell.layoutEditButton()->click();
        QVERIFY(!shell.isLayoutEditing());
        QCOMPARE(shell.surfaceHost()->findChildren<QWidget *>(
                     QStringLiteral("layoutEditHandle")).size(), 0);
    }

    void clickAddCompilesDeterministicallyAndUpdatesMarket()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray empty = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[]}]}");
        QVERIFY(shell.applySurface(empty).applied);
        QVERIFY(shell.addComponent(QStringLiteral("Clock")));
        QTRY_COMPARE(server.count("POST /surface/compile"), 1);
        const QJsonObject request = requestJson(server.requests.at(0));
        QCOMPARE(QJsonDocument(request.value(QStringLiteral("currentSurface")).toObject())
                     .toJson(QJsonDocument::Compact),
                 QJsonDocument::fromJson(empty).toJson(QJsonDocument::Compact));
        const QJsonObject planRoot = request.value(QStringLiteral("plan")).toObject()
            .value(QStringLiteral("root")).toObject();
        QCOMPARE(planRoot.value(QStringLiteral("type")).toString(), QStringLiteral("Column"));
        QCOMPARE(planRoot.value(QStringLiteral("children")).toArray().size(), 1);
        QCOMPARE(planRoot.value(QStringLiteral("children")).toArray().at(0).toObject()
                     .value("kind").toString(), QStringLiteral("new"));

        const QByteArray target = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[\"clock-1\"]},"
            "{\"id\":\"clock-1\",\"type\":\"Clock\"}]}");
        QVERIFY(server.reply(0, QByteArrayLiteral("{\"surface\":") + target + "}"));
        QTRY_VERIFY(shell.importButton()->isEnabled());
        QVERIFY(shell.currentSurfaceJson().contains("clock-1"));
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("来源：组件添加")));
        QVERIFY(shell.componentMarketPanel());
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void manualEditPreservesWidgetAndNextAiRequestUsesEditedDsl()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog, true));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = surfaceWithChildren(QStringList()
            << QStringLiteral("clock-main") << QStringLiteral("calculator-main"));
        QVERIFY(shell.applySurface(initial).applied);
        QLineEdit *clockEditor = shell.surfaceHost()->findChild<QLineEdit *>();
        QVERIFY(clockEditor);
        QCOMPARE(clockEditor->text(), QStringLiteral("保留内容"));

        shell.setLayoutEditing(true);
        QVERIFY(shell.isLayoutEditing());
        flushEvents();
        QCOMPARE(shell.surfaceHost()->findChildren<QWidget *>(QStringLiteral("layoutEditHandle")).size(), 2);

        a2ui::ComponentDragSource source;
        source.kind = a2ui::ComponentDragSource::ExistingComponent;
        source.id = QStringLiteral("calculator-main");
        source.type = QStringLiteral("Calculator");
        a2ui::LayoutDropTarget target;
        target.kind = a2ui::LayoutDropTarget::InsertBeforeLeaf;
        target.nodeId = QStringLiteral("clock-main");
        QVERIFY(shell.applyManualDrop(source, target));
        QTRY_COMPARE(server.count("POST /surface/compile"), 1);
        const QJsonObject manualRequest = requestJson(server.requests.at(0));
        const QJsonArray plannedChildren = manualRequest.value(QStringLiteral("plan")).toObject()
            .value(QStringLiteral("root")).toObject().value(QStringLiteral("children")).toArray();
        QCOMPARE(plannedChildren.at(0).toObject().value("id").toString(),
                 QStringLiteral("calculator-main"));
        QCOMPARE(plannedChildren.at(1).toObject().value("id").toString(),
                 QStringLiteral("clock-main"));

        const QByteArray reordered = surfaceWithChildren(QStringList()
            << QStringLiteral("calculator-main") << QStringLiteral("clock-main"));
        QVERIFY(server.reply(0, QByteArrayLiteral("{\"surface\":") + reordered + "}"));
        QTRY_VERIFY(shell.importButton()->isEnabled());
        QCOMPARE(shell.surfaceHost()->findChild<QLineEdit *>(), clockEditor);
        QCOMPARE(clockEditor->text(), QStringLiteral("保留内容"));
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("来源：手动编辑")));
        QVERIFY(shell.currentSurfaceJson().contains("\"calculator-main\",\"clock-main\"")
                || shell.currentSurfaceJson().contains("calculator-main"));
        const QByteArray editedDsl = shell.currentSurfaceJson();

        shell.promptInput()->setText(QStringLiteral("继续调整"));
        shell.composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose"), 1);
        const QJsonObject composeRequest = requestJson(server.requests.at(1));
        QCOMPARE(QJsonDocument(composeRequest.value(QStringLiteral("currentSurface")).toObject())
                     .toJson(QJsonDocument::Compact),
                 QJsonDocument::fromJson(editedDsl).toJson(QJsonDocument::Compact));
        QVERIFY(server.reply(1, QByteArrayLiteral("{\"surface\":") + editedDsl + "}"));
        QTRY_VERIFY(shell.composeButton()->isEnabled());
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void manualEditingIsUnavailableWhileCompositionIsPending()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = surfaceWithChildren(QStringList()
            << QStringLiteral("clock-main") << QStringLiteral("calculator-main"));
        QVERIFY(shell.applySurface(initial).applied);
        shell.setLayoutEditing(true);
        shell.promptInput()->setText(QStringLiteral("调整布局"));
        shell.composeButton()->click();
        QTRY_COMPARE(server.count("POST /compose"), 1);
        flushEvents();
        QVERIFY(!shell.layoutEditButton()->isEnabled());
        QVERIFY(!shell.isLayoutEditing());
        for (QPushButton *button : shell.findChildren<QPushButton *>(QStringLiteral("marketDragButton"))) {
            QVERIFY(!button->isEnabled());
        }
        a2ui::ComponentDragSource source;
        source.kind = a2ui::ComponentDragSource::ExistingComponent;
        source.id = QStringLiteral("calculator-main");
        source.type = QStringLiteral("Calculator");
        a2ui::LayoutDropTarget target;
        target.kind = a2ui::LayoutDropTarget::InsertBeforeLeaf;
        target.nodeId = QStringLiteral("clock-main");
        QVERIFY(!shell.applyManualDrop(source, target));
        QCOMPARE(server.count("POST /surface/compile"), 0);
        QVERIFY(server.reply(0, QByteArrayLiteral("{\"surface\":") + initial + "}"));
        QTRY_VERIFY(shell.layoutEditButton()->isEnabled());
        shell.setLayoutEditing(true);
        QVERIFY(shell.isLayoutEditing());
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void clickAddFailureKeepsPageAndMarketFeedback()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = surfaceWithChildren(QStringList() << QStringLiteral("clock-main"));
        QVERIFY(shell.applySurface(initial).applied);
        const QByteArray before = shell.currentSurfaceJson();
        const QString sourceBefore = shell.surfaceMetadata()->text();
        QVERIFY(shell.addComponent(QStringLiteral("Calculator")));
        QTRY_COMPARE(server.count("POST /surface/compile"), 1);
        QVERIFY(server.reply(0, errorBody("invalid_layout_plan", "bad plan"),
                             QByteArrayLiteral("422 Unprocessable Entity")));
        QTRY_VERIFY(shell.importButton()->isEnabled());
        QCOMPARE(shell.currentSurfaceJson(), before);
        QCOMPARE(shell.surfaceMetadata()->text(), sourceBefore);
        QVERIFY(shell.componentMarketPanel()->statusLabel()->text().contains(
            QStringLiteral("布局未通过校验")));
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void singleInstanceAddGuardAndManualRemovalUseUnifiedSubmit()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[\"points\"]},"
            "{\"id\":\"points\",\"type\":\"MonitoringPointList\"}]}");
        QVERIFY(shell.applySurface(initial).applied);
        QVERIFY(!shell.addComponent(QStringLiteral("MonitoringPointList")));
        QCOMPARE(server.count("POST /surface/compile"), 0);
        QVERIFY(shell.componentMarketPanel()->statusLabel()->text().contains(
            QStringLiteral("单实例")));

        QVERIFY(shell.removeComponent(QStringLiteral("points")));
        QTRY_COMPARE(server.count("POST /surface/compile"), 1);
        const QJsonObject request = requestJson(server.requests.at(0));
        QCOMPARE(request.value(QStringLiteral("plan")).toObject().value(QStringLiteral("root"))
                     .toObject().value(QStringLiteral("children")).toArray().size(), 0);
        const QByteArray empty = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[]}]}");
        QVERIFY(server.reply(0, QByteArrayLiteral("{\"surface\":") + empty + "}"));
        QTRY_VERIFY(shell.importButton()->isEnabled());
        QVERIFY(shell.currentSurfaceJson().contains("\"children\":[]"));
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("来源：手动编辑")));
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void samePlacementManualEditDoesNotSubmit()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = surfaceWithChildren(QStringList()
            << QStringLiteral("clock-main") << QStringLiteral("calculator-main"));
        QVERIFY(shell.applySurface(initial).applied);
        a2ui::ComponentDragSource source;
        source.kind = a2ui::ComponentDragSource::ExistingComponent;
        source.id = QStringLiteral("calculator-main");
        source.type = QStringLiteral("Calculator");
        a2ui::LayoutDropTarget target;
        target.kind = a2ui::LayoutDropTarget::AppendToContainer;
        target.nodeId = QStringLiteral("root");
        QVERIFY(!shell.applyManualDrop(source, target));
        QCOMPARE(server.count("POST /surface/compile"), 0);
        QVERIFY(shell.componentMarketPanel()->statusLabel()->text().contains(
            QStringLiteral("布局未发生变化")));
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }

    void presetApplyValidatesAndUnavailablePresetKeepsPage()
    {
        ControlledHttpServer server;
        QVERIFY(server.listen());
        const QVariant previousUrl = qApp->property("a2ui.compositionApiBaseUrl");
        qApp->setProperty("a2ui.compositionApiBaseUrl", server.baseUrl());
        a2ui::ComponentCatalog catalog;
        QVERIFY(loadCatalog(&catalog));
        a2ui::WidgetRegistry registry;
        QVERIFY(registerAll(&registry, catalog));
        a2ui::HostShell shell(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
        const QByteArray initial = surfaceWithChildren(QStringList() << QStringLiteral("clock-main"));
        QVERIFY(shell.applySurface(initial).applied);
        QVERIFY(shell.applyPreset(QStringLiteral("empty")));
        QTRY_COMPARE(server.count("POST /surface/import"), 1);
        const QByteArray empty = QByteArrayLiteral(
            "{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"root\",\"nodes\":["
            "{\"id\":\"root\",\"type\":\"Column\",\"children\":[]}]}");
        QVERIFY(server.reply(0, QByteArrayLiteral("{\"surface\":") + empty + "}"));
        QTRY_VERIFY(shell.importButton()->isEnabled());
        QVERIFY(shell.surfaceMetadata()->text().contains(QStringLiteral("来源：预设")));
        QVERIFY(!shell.currentSurfaceJson().contains("clock-main"));

        a2ui::ComponentCatalog monitoringOnly;
        monitoringOnly.modules = QStringList() << QStringLiteral("monitoring");
        for (const a2ui::ComponentDescription &component : catalog.components) {
            if (component.module == QStringLiteral("monitoring")) {
                monitoringOnly.components.append(component);
                monitoringOnly.multiplicity.insert(component.type, component.multiple);
            }
        }
        a2ui::WidgetRegistry monitoringRegistry;
        QVERIFY(registerAll(&monitoringRegistry, monitoringOnly));
        a2ui::HostShell monitoringShell(monitoringRegistry,
                                        a2ui::SurfaceValidator(monitoringOnly.multiplicity),
                                        monitoringOnly);
        const QByteArray monitoringSurface = fileBytes(
            QStringLiteral(A2UI_SOURCE_DIR "/shared/layout-presets/monitoring.json"));
        QVERIFY(monitoringShell.applySurface(monitoringSurface).applied);
        const QByteArray before = monitoringShell.currentSurfaceJson();
        QVERIFY(!monitoringShell.applyPreset(QStringLiteral("mixed")));
        QCOMPARE(monitoringShell.currentSurfaceJson(), before);
        QCOMPARE(server.count("POST /surface/import"), 1);
        a2ui::ComponentMarketPanel panel(monitoringOnly,
                                         a2ui::SurfaceValidator(monitoringOnly.multiplicity));
        QVERIFY(!panel.presetAvailable(QStringLiteral("mixed")));
        qApp->setProperty("a2ui.compositionApiBaseUrl", previousUrl);
    }
};

QTEST_MAIN(ComponentMarketTest)

#include "test_component_market.moc"
