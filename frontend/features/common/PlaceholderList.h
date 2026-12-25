#pragma once

#include <QListWidget>
#include <QPainter>

namespace a2ui {

// A placeholder must never become a selectable list item.
class PlaceholderList : public QListWidget
{
public:
    PlaceholderList(const QString &placeholder, QWidget *parent)
        : QListWidget(parent), placeholder_(placeholder) {}
    void setPlaceholder(const QString &placeholder)
    {
        placeholder_ = placeholder;
        viewport()->update();
    }
    // Expose layout so callers can keep the first visible row stable after
    // updating items in place.
    void relayout() { doItemsLayout(); }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QListWidget::paintEvent(event);
        if (count()) return;
        QPainter painter(viewport());
        painter.setPen(QColor("#586B7B"));
        painter.drawText(viewport()->rect(), Qt::AlignCenter, placeholder_);
    }

private:
    QString placeholder_;
};

} // namespace a2ui
