#pragma once
#include "Icons.h"
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QMap>
#include <QVariant>

namespace a2ui {
inline Glyph componentGlyph(const QString &componentType)
{
    static const QMap<QString, Glyph> icons = {
        {"Calculator", Glyph::Calculator}, {"CalculationHistory", Glyph::History},
        {"CalculationStats", Glyph::Stats}, {"Clock", Glyph::Clock}, {"NotePad", Glyph::Note},
        {"MonitoringPointList", Glyph::Points}, {"EnvironmentOverview", Glyph::Overview},
        {"EnvironmentTrend", Glyph::Trend}, {"AlarmList", Glyph::Alarm}, {"AlarmDetail", Glyph::Detail}
    };
    return icons.value(componentType, Glyph::Grid);
}

inline void initializeCard(QWidget *widget, QVBoxLayout *layout,
                    const QString &componentType, const QString &title)
{
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);
    widget->setAttribute(Qt::WA_StyledBackground, true);
    widget->setObjectName(QStringLiteral("businessCard"));
    widget->setProperty("componentType", componentType);
    widget->setProperty("hostPresentation", QStringLiteral("business-card-v1"));
    widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *header = new QHBoxLayout;
    header->setSpacing(8);
    auto *icon = new QLabel(widget);
    icon->setPixmap(symbol(componentGlyph(componentType),
                           componentType.startsWith("Alarm") ? QColor("#AD5413") : QColor("#08756D"), 20));
    icon->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    header->addWidget(icon);
    QLabel *heading = new QLabel(title, widget);
    heading->setObjectName(QStringLiteral("businessCardTitle"));
    heading->setProperty("componentType", componentType);
    heading->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    header->addWidget(heading, 1);
    layout->addLayout(header);
}

} // namespace a2ui
