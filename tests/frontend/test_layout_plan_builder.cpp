#include "LayoutPlanBuilder.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRectF>
#include <QtTest>

using namespace a2ui;

namespace {

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    return file.readAll();
}

QJsonObject jsonObject(const QByteArray &bytes)
{
    return QJsonDocument::fromJson(bytes).object();
}

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray surface(const QByteArray &root, const QByteArray &nodes)
{
    return QByteArrayLiteral("{\"version\":\"0.1\",\"surfaceId\":\"main\",\"root\":\"")
        + root + QByteArrayLiteral("\",\"nodes\":[") + nodes + QByteArrayLiteral("]}");
}

ComponentDragSource newSource(const char *type)
{
    ComponentDragSource source;
    source.kind = ComponentDragSource::NewComponent;
    source.type = QString::fromLatin1(type);
    return source;
}

ComponentDragSource existingSource(const char *id, const char *type)
{
    ComponentDragSource source;
    source.kind = ComponentDragSource::ExistingComponent;
    source.id = QString::fromLatin1(id);
    source.type = QString::fromLatin1(type);
    return source;
}

LayoutDropTarget target(LayoutDropTarget::Kind kind, const char *nodeId,
                        const char *contextType = "")
{
    LayoutDropTarget result;
    result.kind = kind;
    result.nodeId = QString::fromLatin1(nodeId);
    result.contextType = QString::fromLatin1(contextType);
    return result;
}

}

class LayoutPlanBuilderTest : public QObject
{
    Q_OBJECT

private slots:
    void fromSurfaceMatchesSharedBackendFixtures()
    {
        const QString root = QStringLiteral(A2UI_SOURCE_DIR);
        const QDir surfaces(root + QStringLiteral("/shared/fixtures/surface-spec/valid"));
        const QStringList names = surfaces.entryList(QStringList() << QStringLiteral("*.json"),
                                                     QDir::Files, QDir::Name);
        QVERIFY(!names.isEmpty());
        for (const QString &name : names) {
            QStringList diagnostics;
            const QJsonObject plan = LayoutPlanBuilder::planFromSurface(
                readFile(surfaces.filePath(name)), &diagnostics);
            QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
            const QJsonObject expected = jsonObject(readFile(
                root + QStringLiteral("/shared/fixtures/layout-plan/from-surface/") + name));
            QCOMPARE(compact(plan), compact(expected));
        }
    }

    void clickAddFollowsDeterministicDefaultPlacement()
    {
        QStringList diagnostics;
        const QByteArray empty = surface("root",
            QByteArrayLiteral("{\"id\":\"root\",\"type\":\"Column\",\"children\":[]}"));
        QJsonObject plan = LayoutPlanBuilder::clickAddPlan(empty, QStringLiteral("Clock"), &diagnostics);
        QVERIFY(diagnostics.isEmpty());
        QCOMPARE(plan.value("root").toObject().value("type").toString(), QStringLiteral("Column"));
        QCOMPARE(plan.value("root").toObject().value("children").toArray().size(), 1);
        QCOMPARE(plan.value("root").toObject().value("children").toArray().at(0).toObject()
                     .value("kind").toString(), QStringLiteral("new"));

        const QByteArray column = surface("root",
            QByteArrayLiteral("{\"id\":\"root\",\"type\":\"Column\",\"children\":[\"clock-main\"]},"
                              "{\"id\":\"clock-main\",\"type\":\"Clock\"}"));
        plan = LayoutPlanBuilder::clickAddPlan(column, QStringLiteral("Calculator"), &diagnostics);
        QVERIFY(diagnostics.isEmpty());
        QCOMPARE(plan.value("root").toObject().value("type").toString(), QStringLiteral("Column"));
        QCOMPARE(plan.value("root").toObject().value("children").toArray().size(), 2);

        const QByteArray row = surface("root",
            QByteArrayLiteral("{\"id\":\"root\",\"type\":\"Row\",\"children\":[\"clock-main\"]},"
                              "{\"id\":\"clock-main\",\"type\":\"Clock\"}"));
        plan = LayoutPlanBuilder::clickAddPlan(row, QStringLiteral("Calculator"), &diagnostics);
        QVERIFY(diagnostics.isEmpty());
        QCOMPARE(plan.value("root").toObject().value("type").toString(), QStringLiteral("Column"));
        const QJsonArray outerChildren = plan.value("root").toObject().value("children").toArray();
        QCOMPARE(outerChildren.size(), 2);
        QCOMPARE(outerChildren.at(0).toObject().value("kind").toString(), QStringLiteral("layout"));
        QCOMPARE(outerChildren.at(1).toObject().value("kind").toString(), QStringLiteral("new"));

        const QByteArray rootLeaf = surface("calculator-main",
            QByteArrayLiteral("{\"id\":\"calculator-main\",\"type\":\"Calculator\"}"));
        plan = LayoutPlanBuilder::clickAddPlan(rootLeaf, QStringLiteral("Clock"), &diagnostics);
        QVERIFY(diagnostics.isEmpty());
        QCOMPARE(plan.value("root").toObject().value("type").toString(), QStringLiteral("Column"));
        const QJsonArray leafChildren = plan.value("root").toObject().value("children").toArray();
        QCOMPARE(leafChildren.size(), 2);
        QCOMPARE(leafChildren.at(0).toObject().value("kind").toString(), QStringLiteral("existing"));
        QCOMPARE(leafChildren.at(1).toObject().value("kind").toString(), QStringLiteral("new"));
    }

    void manualMovePreservesIdentityWeightsAndContainerProperties()
    {
        const QByteArray weighted = readFile(QStringLiteral(A2UI_SOURCE_DIR)
            + QStringLiteral("/shared/fixtures/surface-spec/valid/weighted-highlight.json"));
        QStringList diagnostics;
        QJsonObject plan = LayoutPlanBuilder::manualEditPlan(weighted,
            existingSource("history-main", "CalculationHistory"),
            target(LayoutDropTarget::InsertBeforeLeaf, "calculator-main"), &diagnostics);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
        QJsonArray children = plan.value("root").toObject().value("children").toArray();
        QCOMPARE(children.size(), 2);
        QCOMPARE(children.at(0).toObject().value("id").toString(), QStringLiteral("history-main"));
        QCOMPARE(children.at(0).toObject().value("weight").toInt(), 1);
        QCOMPARE(children.at(1).toObject().value("id").toString(), QStringLiteral("calculator-main"));
        QCOMPARE(children.at(1).toObject().value("weight").toInt(), 2);

        const QByteArray sidebar = readFile(QStringLiteral(A2UI_SOURCE_DIR)
            + QStringLiteral("/shared/fixtures/surface-spec/valid/sidebar.json"));
        diagnostics.clear();
        plan = LayoutPlanBuilder::manualEditPlan(sidebar,
            existingSource("clock-main", "Clock"),
            target(LayoutDropTarget::AppendToContainer, "content"), &diagnostics);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
        const QJsonArray rootChildren = plan.value("root").toObject().value("children").toArray();
        QCOMPARE(rootChildren.size(), 2);
        const QJsonObject left = rootChildren.at(0).toObject();
        const QJsonObject right = rootChildren.at(1).toObject();
        QCOMPARE(left.value("weight").toInt(), 1);
        QCOMPARE(left.value("gap").toString(), QStringLiteral("small"));
        QCOMPARE(left.value("children").toArray().size(), 1);
        QCOMPARE(left.value("children").toArray().at(0).toObject().value("id").toString(),
                 QStringLiteral("stats-main"));
        QCOMPARE(right.value("weight").toInt(), 3);
        QCOMPARE(right.value("children").toArray().size(), 3);
        QCOMPARE(right.value("children").toArray().at(2).toObject().value("id").toString(),
                 QStringLiteral("clock-main"));
        QCOMPARE(right.value("children").toArray().at(2).toObject().value("type").toString(),
                 QStringLiteral("Clock"));
    }

    void manualWrapCreatesOrthogonalContainerAndTransfersWeight()
    {
        const QByteArray weighted = readFile(QStringLiteral(A2UI_SOURCE_DIR)
            + QStringLiteral("/shared/fixtures/surface-spec/valid/weighted-highlight.json"));
        QStringList diagnostics;
        const QJsonObject plan = LayoutPlanBuilder::manualEditPlan(weighted,
            newSource("Clock"),
            target(LayoutDropTarget::WrapLeafAfter, "calculator-main"), &diagnostics);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
        const QJsonArray children = plan.value("root").toObject().value("children").toArray();
        QCOMPARE(children.size(), 2);
        const QJsonObject wrapper = children.at(0).toObject();
        QCOMPARE(wrapper.value("kind").toString(), QStringLiteral("layout"));
        QCOMPARE(wrapper.value("type").toString(), QStringLiteral("Column"));
        QCOMPARE(wrapper.value("weight").toInt(), 2);
        const QJsonArray wrappedChildren = wrapper.value("children").toArray();
        QCOMPARE(wrappedChildren.size(), 2);
        QCOMPARE(wrappedChildren.at(0).toObject().value("id").toString(),
                 QStringLiteral("calculator-main"));
        QVERIFY(!wrappedChildren.at(0).toObject().contains(QStringLiteral("weight")));
        QCOMPARE(wrappedChildren.at(1).toObject().value("kind").toString(), QStringLiteral("new"));

        const QByteArray rootLeaf = surface("calculator-main",
            QByteArrayLiteral("{\"id\":\"calculator-main\",\"type\":\"Calculator\"}"));
        diagnostics.clear();
        const QJsonObject rootPlan = LayoutPlanBuilder::manualEditPlan(rootLeaf,
            newSource("Clock"),
            target(LayoutDropTarget::WrapLeafBefore, "calculator-main", "Row"), &diagnostics);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
        QCOMPARE(rootPlan.value("root").toObject().value("type").toString(), QStringLiteral("Row"));
        const QJsonArray rootChildren = rootPlan.value("root").toObject().value("children").toArray();
        QCOMPARE(rootChildren.size(), 2);
        QCOMPARE(rootChildren.at(0).toObject().value("kind").toString(), QStringLiteral("new"));
        QCOMPARE(rootChildren.at(1).toObject().value("id").toString(),
                 QStringLiteral("calculator-main"));
    }

    void deletionKeepsContainersAndHandlesRootLeaf()
    {
        const QByteArray sidebar = readFile(QStringLiteral(A2UI_SOURCE_DIR)
            + QStringLiteral("/shared/fixtures/surface-spec/valid/sidebar.json"));
        QStringList diagnostics;
        QJsonObject plan = LayoutPlanBuilder::removeLeafPlan(sidebar, QStringLiteral("clock-main"),
                                                             &diagnostics);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
        const QJsonArray rootChildren = plan.value("root").toObject().value("children").toArray();
        QCOMPARE(rootChildren.size(), 2);
        QCOMPARE(rootChildren.at(0).toObject().value("children").toArray().size(), 1);
        QCOMPARE(rootChildren.at(1).toObject().value("weight").toInt(), 3);

        const QByteArray rootLeaf = surface("calculator-main",
            QByteArrayLiteral("{\"id\":\"calculator-main\",\"type\":\"Calculator\"}"));
        diagnostics.clear();
        plan = LayoutPlanBuilder::removeLeafPlan(rootLeaf, QStringLiteral("calculator-main"),
                                                 &diagnostics);
        QVERIFY(diagnostics.isEmpty());
        QCOMPARE(plan.value("root").toObject().value("type").toString(), QStringLiteral("Column"));
        QCOMPARE(plan.value("root").toObject().value("children").toArray().size(), 0);
    }

    void samePlacementIsDetectedAsNoOp()
    {
        const QByteArray topBottom = readFile(QStringLiteral(A2UI_SOURCE_DIR)
            + QStringLiteral("/shared/fixtures/surface-spec/valid/top-bottom.json"));
        QStringList diagnostics;
        const QJsonObject current = LayoutPlanBuilder::planFromSurface(topBottom, &diagnostics);
        QVERIFY(diagnostics.isEmpty());
        const QJsonObject targetPlan = LayoutPlanBuilder::manualEditPlan(topBottom,
            existingSource("history-main", "CalculationHistory"),
            target(LayoutDropTarget::AppendToContainer, "root"), &diagnostics);
        QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.join(QStringLiteral("; "))));
        QVERIFY(LayoutPlanBuilder::plansEqual(current, targetPlan));
    }

    void invalidSourcesTargetsAndPayloadsAreRejected()
    {
        const QByteArray sidebar = readFile(QStringLiteral(A2UI_SOURCE_DIR)
            + QStringLiteral("/shared/fixtures/surface-spec/valid/sidebar.json"));
        QStringList diagnostics;
        QVERIFY(LayoutPlanBuilder::manualEditPlan(sidebar,
            existingSource("root", "Row"),
            target(LayoutDropTarget::AppendToContainer, "content"), &diagnostics).isEmpty());
        QVERIFY(!diagnostics.isEmpty());
        diagnostics.clear();
        QVERIFY(LayoutPlanBuilder::manualEditPlan(sidebar,
            existingSource("clock-main", "Clock"),
            target(LayoutDropTarget::InsertBeforeLeaf, "clock-main"), &diagnostics).isEmpty());
        QVERIFY(!diagnostics.isEmpty());

        ComponentDragSource source = newSource("Clock");
        ComponentDragSource decoded;
        QString diagnostic;
        QVERIFY(ComponentDragSource::decode(source.encode(), &decoded, &diagnostic));
        QCOMPARE(static_cast<int>(decoded.kind), static_cast<int>(ComponentDragSource::NewComponent));
        QCOMPARE(decoded.type, QStringLiteral("Clock"));
        QVERIFY(!ComponentDragSource::decode(
            QByteArrayLiteral("{\"version\":\"0.1\",\"kind\":\"new\",\"type\":\"Clock\",\"extra\":1}"),
            &decoded, &diagnostic));
        QVERIFY(!ComponentDragSource::decode(
            QByteArrayLiteral("{\"version\":\"0.1\",\"kind\":\"existing\",\"type\":\"Clock\"}"),
            &decoded, &diagnostic));
        QVERIFY(!ComponentDragSource::decode(
            QByteArrayLiteral("{\"version\":\"0.1\",\"kind\":\"new\",\"type\":\"Grid\"}"),
            &decoded, &diagnostic));
    }

    void dropResolverUsesLeafEdgesAndContainerGeometry()
    {
        const QByteArray row = surface("root",
            QByteArrayLiteral("{\"id\":\"root\",\"type\":\"Row\",\"children\":[\"a\",\"b\"]},"
                              "{\"id\":\"a\",\"type\":\"Calculator\"},"
                              "{\"id\":\"b\",\"type\":\"Clock\"}"));
        QMap<QString, QRectF> rects;
        rects.insert("root", QRectF(0, 0, 400, 200));
        rects.insert("a", QRectF(0, 0, 200, 200));
        rects.insert("b", QRectF(200, 0, 200, 200));
        LayoutDropTarget result;
        QString diagnostic;
        QVERIFY(LayoutDropResolver::resolve(row, rects, QPointF(10, 100), newSource("Clock"),
                                            &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::InsertBeforeLeaf));
        QCOMPARE(result.nodeId, QStringLiteral("a"));
        QCOMPARE(result.contextType, QStringLiteral("Row"));

        QVERIFY(LayoutDropResolver::resolve(row, rects, QPointF(190, 100), newSource("Clock"),
                                            &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::InsertAfterLeaf));

        QVERIFY(LayoutDropResolver::resolve(row, rects, QPointF(100, 5), newSource("Clock"),
                                            &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::WrapLeafBefore));

        QVERIFY(LayoutDropResolver::resolve(row, rects, QPointF(100, 195), newSource("Clock"),
                                            &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::WrapLeafAfter));

        QVERIFY(!LayoutDropResolver::resolve(row, rects, QPointF(100, 100),
                                             existingSource("a", "Calculator"), &result, &diagnostic));
        QVERIFY(!diagnostic.isEmpty());

        const QByteArray container = surface("root",
            QByteArrayLiteral("{\"id\":\"root\",\"type\":\"Column\",\"children\":[\"a\"]},"
                              "{\"id\":\"a\",\"type\":\"Calculator\"}"));
        QMap<QString, QRectF> containerRects;
        containerRects.insert("root", QRectF(0, 0, 400, 400));
        containerRects.insert("a", QRectF(0, 0, 100, 100));
        QVERIFY(LayoutDropResolver::resolve(container, containerRects, QPointF(300, 300),
                                            newSource("Clock"), &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::AppendToContainer));
        QCOMPARE(result.nodeId, QStringLiteral("root"));

        const QByteArray rootLeaf = surface("calculator-main",
            QByteArrayLiteral("{\"id\":\"calculator-main\",\"type\":\"Calculator\"}"));
        QMap<QString, QRectF> rootRects;
        rootRects.insert("calculator-main", QRectF(0, 0, 200, 100));
        QVERIFY(LayoutDropResolver::resolve(rootLeaf, rootRects, QPointF(100, 5),
                                            newSource("Clock"), &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::WrapLeafBefore));
        QCOMPARE(result.contextType, QStringLiteral("Column"));
        QVERIFY(LayoutDropResolver::resolve(rootLeaf, rootRects, QPointF(5, 50),
                                            newSource("Clock"), &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::WrapLeafBefore));
        QCOMPARE(result.contextType, QStringLiteral("Row"));
        QVERIFY(LayoutDropResolver::resolve(rootLeaf, rootRects, QPointF(195, 50),
                                            newSource("Clock"), &result, &diagnostic));
        QCOMPARE(static_cast<int>(result.kind), static_cast<int>(LayoutDropTarget::WrapLeafAfter));
        QCOMPARE(result.contextType, QStringLiteral("Row"));
    }
};

QTEST_GUILESS_MAIN(LayoutPlanBuilderTest)

#include "test_layout_plan_builder.moc"
