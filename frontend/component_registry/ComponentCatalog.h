#pragma once
#include <QByteArray>
#include <QMap>
#include <QStringList>

namespace a2ui {
class WidgetRegistry;

struct ComponentCatalog
{
    QMap<QString, bool> multiplicity;
    QStringList modules;
    QByteArray digest;
    QString defaultPreset;
    static bool load(ComponentCatalog *catalog, QString *error);
    bool matches(const WidgetRegistry &registry, QString *error) const;
};
}
