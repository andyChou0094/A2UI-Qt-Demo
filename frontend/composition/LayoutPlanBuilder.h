#ifndef A2UI_LAYOUT_PLAN_BUILDER_H
#define A2UI_LAYOUT_PLAN_BUILDER_H

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

namespace a2ui {

struct ComponentDragSource
{
    enum Kind {
        NewComponent,
        ExistingComponent
    };

    Kind kind = NewComponent;
    QString type;
    QString id;

    static QByteArray mimeType();
    QByteArray encode() const;
    static bool decode(const QByteArray &payload, ComponentDragSource *source,
                       QString *diagnostic);
};

struct LayoutDropTarget
{
    enum Kind {
        AppendToContainer,
        InsertBeforeLeaf,
        InsertAfterLeaf,
        WrapLeafBefore,
        WrapLeafAfter
    };

    Kind kind = AppendToContainer;
    QString nodeId;
    // Only used when wrapping a root business leaf; root has no parent axis.
    QString rootWrapType;
    // Preview orientation: parent container type or root wrapper type.
    QString contextType;
};

class LayoutDropResolver
{
public:
    static bool resolve(const QByteArray &surfaceJson,
                        const QMap<QString, QRectF> &nodeRects,
                        const QPointF &position,
                        const ComponentDragSource &source,
                        LayoutDropTarget *target,
                        QString *diagnostic);
};

class LayoutPlanBuilder
{
public:
    static QJsonObject planFromSurface(const QByteArray &surfaceJson,
                                       QStringList *diagnostics);
    static QJsonObject clickAddPlan(const QByteArray &surfaceJson,
                                    const QString &componentType,
                                    QStringList *diagnostics);
    static QJsonObject manualEditPlan(const QByteArray &surfaceJson,
                                      const ComponentDragSource &source,
                                      const LayoutDropTarget &target,
                                      QStringList *diagnostics);
    static QJsonObject removeLeafPlan(const QByteArray &surfaceJson,
                                      const QString &leafId,
                                      QStringList *diagnostics);
    static QByteArray compactJson(const QJsonObject &object);
    static bool plansEqual(const QJsonObject &left, const QJsonObject &right);
};

}

#endif
