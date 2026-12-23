#include "ComponentCatalog.h"
#include "WidgetRegistry.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

static void initializeCatalogResource()
{
    Q_INIT_RESOURCE(catalog);
}

namespace a2ui {

bool ComponentCatalog::load(ComponentCatalog *catalog, QString *error)
{
    initializeCatalogResource();
    const QString configured = qEnvironmentVariable("A2UI_CATALOG_PATH");
    QFile file(configured.isEmpty() ? QStringLiteral(":/a2ui/component-catalog.json") : configured);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("Catalog 无法读取：%1").arg(file.errorString());
        return false;
    }
    const QByteArray bytes = file.readAll();
    const QJsonObject document = QJsonDocument::fromJson(bytes).object();
    if (document.value("catalogVersion").toString() != QStringLiteral("0.2")
        || !document.value("components").isArray() || !document.value("modules").isArray()) {
        *error = QStringLiteral("Catalog 格式或版本无效");
        return false;
    }
    ComponentCatalog result;
    result.digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    result.defaultPreset = document.value("defaultPreset").toString();
    const QRegularExpression namePattern(QStringLiteral("\\A[a-z][a-z0-9_]*\\z"));
    if (!namePattern.match(result.defaultPreset).hasMatch()) {
        *error = QStringLiteral("Catalog 默认预设无效");
        return false;
    }
    for (const QJsonValue &value : document.value("modules").toArray()) {
        const QString module = value.toString();
        if (!namePattern.match(module).hasMatch() || result.modules.contains(module)) {
            *error = QStringLiteral("Catalog 模块重复或无效");
            return false;
        }
        result.modules.append(module);
    }
    const QRegularExpression typePattern(QStringLiteral("\\A[A-Za-z][A-Za-z0-9_-]{0,63}\\z"));
    for (const QJsonValue &value : document.value("components").toArray()) {
        const QJsonObject component = value.toObject();
        const QString type = component.value("type").toString();
        if (!typePattern.match(type).hasMatch() || type == QStringLiteral("Row") || type == QStringLiteral("Column")
            || result.multiplicity.contains(type) || !component.value("multiple").isBool()
            || !result.modules.contains(component.value("module").toString())
            || component.value("displayName").toString().trimmed().isEmpty()
            || component.value("version").toString().trimmed().isEmpty()
            || component.value("description").toString().trimmed().isEmpty()
            || !component.value("allowedDisplayFields").isArray()
            || !component.value("allowedDisplayFields").toArray().isEmpty()
            || !component.value("layoutHints").isObject()) {
            *error = QStringLiteral("Catalog 组件定义无效：%1").arg(type);
            return false;
        }
        result.multiplicity.insert(type, component.value("multiple").toBool());
        ComponentDescription description;
        description.type = type;
        description.displayName = component.value("displayName").toString();
        description.module = component.value("module").toString();
        description.version = component.value("version").toString();
        description.description = component.value("description").toString();
        description.multiple = component.value("multiple").toBool();
        description.layoutHints = component.value("layoutHints").toObject();
        result.components.append(description);
    }
    *catalog = result;
    return true;
}

bool ComponentCatalog::matches(const WidgetRegistry &registry, QString *error) const
{
    if (multiplicity.keys() != registry.types()) {
        *error = QStringLiteral("Catalog 与已注册工厂不一致。Catalog: %1；Registry: %2")
            .arg(QStringList(multiplicity.keys()).join(", "), registry.types().join(", "));
        return false;
    }
    return true;
}

}
