#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QStringList>

namespace a2ui {
class WidgetRegistry;

struct ComponentDescription
{
    QString type;
    QString displayName;
    QString module;
    QString version;
    QString description;
    bool multiple = false;
    QJsonObject layoutHints;
};

struct ComponentCatalog
{
    QMap<QString, bool> multiplicity;
    QList<ComponentDescription> components;
    QStringList modules;
    QByteArray digest;
    QString defaultPreset;
    static bool load(ComponentCatalog *catalog, QString *error);
    bool matches(const WidgetRegistry &registry, QString *error) const;
};
}
