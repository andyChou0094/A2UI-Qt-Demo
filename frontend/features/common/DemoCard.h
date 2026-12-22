#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QVariant>

namespace a2ui {
inline void initializeCard(QWidget *widget, QVBoxLayout *layout,
                    const QString &componentType, const QString &title)
{
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);
    widget->setAttribute(Qt::WA_StyledBackground, true);
    widget->setObjectName(QStringLiteral("businessCard"));
    widget->setProperty("componentType", componentType);
    widget->setProperty("hostPresentation", QStringLiteral("business-card-v1"));
    widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QLabel *heading = new QLabel(title, widget);
    heading->setObjectName(QStringLiteral("businessCardTitle"));
    heading->setProperty("componentType", componentType);
    layout->addWidget(heading);
}

} // namespace a2ui
