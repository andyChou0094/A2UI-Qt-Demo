#ifndef A2UI_COMPONENT_MARKET_PANEL_H
#define A2UI_COMPONENT_MARKET_PANEL_H

#include "ComponentCatalog.h"
#include "SurfaceValidator.h"

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QStringList>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

namespace a2ui {

class ComponentMarketPanel : public QWidget
{
    Q_OBJECT
public:
    ComponentMarketPanel(const ComponentCatalog &catalog,
                         const SurfaceValidator &validator,
                         QWidget *parent = 0);

    void setState(const QByteArray &currentSurface,
                  bool busy,
                  bool layoutEditing,
                  const QString &message = QString());

    QStringList presetIds() const;
    bool presetAvailable(const QString &presetId) const;
    QLineEdit *searchInput() const;
    QComboBox *moduleFilter() const;
    QLabel *statusLabel() const;
    QScrollArea *scrollArea() const;
    QWidget *contentWidget() const;

signals:
    void addRequested(const QString &componentType);
    void presetApplyRequested(const QString &presetId);
    void dragRequested(const QString &componentType, QWidget *sourceWidget);

private:
    struct Preset {
        QString id;
        QString name;
        QString description;
        QStringList componentTypes;
        QStringList missingTypes;
        QStringList requiredDisplayNames;
        QString diagnostic;
        bool available = false;
    };

    void loadPresets();
    void rebuildContent();
    void rebuildPresets();
    int componentCount(const QString &type) const;
    bool hasValidSurface() const;
    QString moduleLabel(const QString &module) const;

    ComponentCatalog catalog_;
    SurfaceValidator validator_;
    QList<Preset> presets_;
    QByteArray currentSurface_;
    QMap<QString, int> typeCounts_;
    bool surfaceValid_ = false;
    bool busy_ = false;
    bool layoutEditing_ = false;
    QString statusMessage_;

    QLineEdit *searchInput_;
    QComboBox *moduleFilter_;
    QLabel *statusLabel_;
    QScrollArea *scrollArea_;
    QWidget *content_;
    QVBoxLayout *contentLayout_;
    QStringList presetLoadDiagnostics_;
};

}

#endif
