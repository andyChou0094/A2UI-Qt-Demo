#include "MonitoringRegistration.h"
#include "MonitoringService.h"
#include "WidgetRegistry.h"
#include "DemoCard.h"
#include "PlaceholderList.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QVBoxLayout>
#include <cmath>
#include <functional>
#include <memory>

namespace a2ui {
namespace {

QJsonObject findItem(const QJsonArray &values, const QString &id)
{
    for (const QJsonValue &value : values) {
        const QJsonObject item = value.toObject();
        if (item.value("id").toString() == id) return item;
    }
    return {};
}

QString pointName(const QJsonObject &snapshot, const QString &id)
{
    return findItem(snapshot.value("points").toArray(), id).value("name").toString(id);
}

QString localTime(const QString &value, const QString &format)
{
    const auto time = QDateTime::fromString(value, Qt::ISODate);
    return time.isValid() ? time.toLocalTime().toString(format) : value;
}

QDateTime parsedTime(const QJsonValue &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODate);
}

QString metricCaption(const QString &metric)
{
    return metric == QStringLiteral("humidity") ? QStringLiteral("湿度") : QStringLiteral("温度");
}

QString valueText(const QString &metric, double value, int decimals = 1)
{
    const QString number = QString::number(value, 'f', decimals);
    return metric == QStringLiteral("humidity") ? number + QStringLiteral("%")
                                                : number + QStringLiteral(" °C");
}

QString thresholdText(const QString &metric, double value)
{
    const bool whole = qAbs(value - qRound(value)) < 0.05;
    return valueText(metric, value, whole ? 0 : 1);
}

QString deviationText(const QString &metric, double deviation)
{
    return metric == QStringLiteral("humidity")
        ? QString::number(deviation, 'f', 1) + QStringLiteral(" 个百分点")
        : QString::number(deviation, 'f', 1) + QStringLiteral(" °C");
}

QString alarmType(const QString &metric, const QString &direction)
{
    if (metric == QStringLiteral("humidity"))
        return direction == QStringLiteral("high") ? QStringLiteral("高湿") : QStringLiteral("低湿");
    return direction == QStringLiteral("high") ? QStringLiteral("高温") : QStringLiteral("低温");
}

QString triggerBasis(const QJsonObject &alarm)
{
    const QString metric = alarm.value("metric").toString();
    const QString direction = alarm.value("direction").toString();
    const double trigger = alarm.value(metric).toDouble();
    const double threshold = alarm.value("threshold").toDouble();
    const bool equal = qAbs(trigger - threshold) < 0.0001;
    QString relation;
    if (direction == QStringLiteral("high"))
        relation = equal ? QStringLiteral("达到上限") : QStringLiteral("超过上限");
    else
        relation = equal ? QStringLiteral("达到下限") : QStringLiteral("低于下限");
    return QStringLiteral("%1：触发值 %2，%3 %4（阈值 %5）")
        .arg(alarmType(metric, direction), valueText(metric, trigger),
             relation, deviationText(metric, qAbs(trigger - threshold)),
             thresholdText(metric, threshold));
}

QString alarmRange(const QJsonObject &alarm)
{
    return alarm.value("direction").toString() == QStringLiteral("high")
        ? QStringLiteral("上限") : QStringLiteral("下限");
}

QString rangeHint()
{
    return QStringLiteral("该告警已超出当前趋势范围");
}

class TrendChart : public QWidget
{
public:
    explicit TrendChart(QWidget *parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("trendChart"));
        setMinimumSize(164, 130);
        setMouseTracking(true);
        setAccessibleName(QStringLiteral("环境趋势图"));
    }
    void setHoverHandler(std::function<void(const QString &)> handler) { hoverHandler_ = std::move(handler); }
    void setState(const QJsonArray &samples, const QString &metric, const QJsonObject &limits,
                  const QJsonObject &point, const QJsonObject &alarm)
    {
        samples_ = samples;
        metric_ = metric;
        hasLimits_ = limits.value("low").isDouble() && limits.value("high").isDouble()
            && limits.value("low").toDouble() < limits.value("high").toDouble();
        low_ = limits.value("low").toDouble();
        high_ = limits.value("high").toDouble();
        pointId_ = point.value("id").toString();
        eventIndex_ = -1;
        eventInWindow_ = false;
        eventOnLatest_ = false;
        if (!alarm.isEmpty() && alarm.value("pointId").toString() == pointId_
            && alarm.value("metric").toString() == metric_) {
            const QDateTime trigger = parsedTime(alarm.value("observedAt"));
            for (int index = 0; index < samples_.size(); ++index) {
                if (parsedTime(samples_.at(index).toObject().value("observedAt")) == trigger) {
                    eventIndex_ = index;
                    eventInWindow_ = true;
                    eventOnLatest_ = index == samples_.size() - 1;
                    break;
                }
            }
        }
        setProperty("selectedEventInWindow", eventInWindow_);
        setProperty("selectedEventOnLatest", eventOnLatest_);
        setProperty("selectedEventIndex", eventIndex_);
        setProperty("latestIndex", samples_.size() - 1);
        setProperty("metric", metric_);
        setProperty("thresholdLow", hasLimits_ ? QVariant(low_) : QVariant());
        setProperty("thresholdHigh", hasLimits_ ? QVariant(high_) : QVariant());
        int abnormal = 0;
        if (hasLimits_)
            for (const auto &value : samples_) {
                const double sample = value.toObject().value(metric_).toDouble();
                if (sample >= high_ || sample <= low_) ++abnormal;
            }
        setProperty("abnormalCount", abnormal);
        setAccessibleName(metric_ == QStringLiteral("humidity")
            ? QStringLiteral("湿度趋势，单位为百分比") : QStringLiteral("温度趋势，单位为摄氏度"));
        update();
    }
    void clearHover()
    {
        if (hoverIndex_ < 0) return;
        hoverIndex_ = -1;
        if (hoverHandler_) hoverHandler_(QString());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto font = painter.font();
        font.setPixelSize(12);
        painter.setFont(font);
        const QString key = metric_ == QStringLiteral("humidity") ? QStringLiteral("humidity") : QStringLiteral("temperature");
        const QColor accent(metric_ == QStringLiteral("humidity") ? "#3269BE" : "#087D73");
        const QColor muted("#576A7C");
        const QColor abnormalColor("#AD5413");
        const QColor eventColor("#B45309");
        const QRect chart = rect().adjusted(38, 14, -12, -26);
        if (chart.width() <= 8 || chart.height() <= 8) return;

        double bottom = hasLimits_ ? low_ : 0.0;
        double top = hasLimits_ ? high_ : (metric_ == QStringLiteral("humidity") ? 100.0 : 40.0);
        for (const auto &sample : samples_) {
            const double value = sample.toObject().value(key).toDouble();
            bottom = qMin(bottom, value);
            top = qMax(top, value);
        }
        bottom = std::floor((bottom - 1.0) / 4.0) * 4.0;
        top = std::ceil((top + 1.0) / 4.0) * 4.0;
        if (top - bottom < 8.0) top = bottom + 8.0;
        const double span = top - bottom;

        for (int i = 0; i <= 4; ++i) {
            const int y = chart.top() + (chart.height() - 1) * i / 4;
            painter.setPen(QColor("#DFE8EB"));
            painter.drawLine(chart.left(), y, chart.right(), y);
            painter.setPen(muted);
            painter.drawText(QRect(0, y - 10, chart.left() - 8, 20), Qt::AlignRight | Qt::AlignVCenter,
                             QString::number(top - span * i / 4.0, 'f', 0));
        }
        if (samples_.isEmpty()) {
            painter.drawText(chart, Qt::AlignCenter, QStringLiteral("暂无趋势"));
            return;
        }
        const auto xAt = [chart](int index, int size) {
            return chart.left() + (chart.width() - 1.0) * index / qMax(1, size - 1);
        };
        const auto yAt = [chart, bottom, span](double value) {
            return chart.bottom() - (chart.height() - 1.0) * (value - bottom) / span;
        };
        if (hasLimits_) {
            const auto limitLine = [&](double value, const QString &label, const QString &color) {
                const double y = yAt(value);
                if (y < chart.top() - 1 || y > chart.bottom() + 1) return;
                QPen pen(QColor(color), 1.3, Qt::DashLine);
                painter.setPen(pen);
                painter.drawLine(QPointF(chart.left(), y), QPointF(chart.right(), y));
                painter.setPen(QColor(color));
                painter.drawText(QRect(chart.left() + 2, int(y) - 18, chart.width() - 4, 16),
                                 Qt::AlignLeft | Qt::AlignVCenter, label);
            };
            limitLine(high_, QStringLiteral("上限 %1").arg(thresholdText(metric_, high_)), QStringLiteral("#B45309"));
            limitLine(low_, QStringLiteral("下限 %1").arg(thresholdText(metric_, low_)), QStringLiteral("#295CA6"));
        }
        const auto timeAt = [this](int index) {
            return localTime(samples_.at(index).toObject().value("observedAt").toString(), "HH:mm:ss");
        };
        const QRect times(chart.left(), chart.bottom() + 5, chart.width(), 20);
        if (samples_.size() > 1) painter.drawText(times, Qt::AlignLeft, timeAt(0));
        painter.drawText(times, Qt::AlignRight, timeAt(samples_.size() - 1));

        QPolygonF line;
        for (int index = 0; index < samples_.size(); ++index) {
            const double value = samples_.at(index).toObject().value(key).toDouble();
            line << QPointF(xAt(index, samples_.size()), yAt(value));
        }
        if (line.size() > 1) {
            QPolygonF area = line;
            area << chart.bottomRight() << chart.bottomLeft();
            painter.setPen(Qt::NoPen);
            QColor fill(accent);
            fill.setAlpha(23);
            painter.setBrush(fill);
            painter.drawPolygon(area);
            painter.setPen(QPen(accent, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(line);
        }
        if (hasLimits_) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(abnormalColor);
            for (int index = 0; index < samples_.size(); ++index) {
                const double value = samples_.at(index).toObject().value(key).toDouble();
                if (value >= high_ || value <= low_)
                    painter.drawEllipse(QPointF(xAt(index, samples_.size()), yAt(value)), 3.2, 3.2);
            }
        }
        if (hoverIndex_ >= 0 && hoverIndex_ < samples_.size()) {
            painter.setPen(QPen(QColor("#94A7B5"), 1, Qt::DotLine));
            const double x = xAt(hoverIndex_, samples_.size());
            painter.drawLine(QPointF(x, chart.top()), QPointF(x, chart.bottom()));
        }
        const QPointF latest = line.last();
        painter.setPen(QPen(Qt::white, 2));
        painter.setBrush(accent);
        painter.drawEllipse(latest, 4.5, 4.5);
        if (eventIndex_ >= 0 && eventIndex_ < samples_.size()) {
            const QPointF event(line.at(eventIndex_));
            painter.setBrush(eventColor);
            painter.setPen(QPen(eventColor, 2.2));
            painter.drawEllipse(event, 7.0, 7.0);
            painter.setBrush(eventIndex_ == samples_.size() - 1 ? accent : eventColor);
            painter.setPen(QPen(Qt::white, 1.5));
            painter.drawEllipse(event, 3.6, 3.6);
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        const QRect chart = rect().adjusted(38, 14, -12, -26);
        int index = -1;
        if (!samples_.isEmpty() && chart.contains(event->pos())) {
            index = qRound((event->pos().x() - chart.left()) * (samples_.size() - 1.0)
                           / qMax(1, chart.width() - 1));
            index = qBound(0, index, samples_.size() - 1);
        }
        if (index == hoverIndex_) return;
        hoverIndex_ = index;
        if (hoverHandler_) hoverHandler_(index < 0 ? QString() : sampleHint(index));
        update();
    }
    void leaveEvent(QEvent *) override { clearHover(); }

private:
    QString sampleHint(int index) const
    {
        const QJsonObject sample = samples_.at(index).toObject();
        const double value = sample.value(metric_ == QStringLiteral("humidity")
            ? QStringLiteral("humidity") : QStringLiteral("temperature")).toDouble();
        return QStringLiteral("采样 %1 · %2")
            .arg(localTime(sample.value("observedAt").toString(), "MM-dd HH:mm:ss"),
                 valueText(metric_ == QStringLiteral("humidity") ? QStringLiteral("humidity")
                                                                 : QStringLiteral("temperature"), value));
    }
    QJsonArray samples_;
    QString metric_ = QStringLiteral("temperature");
    QString pointId_;
    std::function<void(const QString &)> hoverHandler_;
    int eventIndex_ = -1;
    int hoverIndex_ = -1;
    double low_ = 0;
    double high_ = 0;
    bool hasLimits_ = false;
    bool eventInWindow_ = false;
    bool eventOnLatest_ = false;
};

QString trendEventHint(MonitoringService *service, MonitoringContext *context,
                       const QString &metric, const QString &pointId)
{
    const QJsonObject snapshot = service->snapshot();
    const QJsonObject alarm = findItem(snapshot.value("alarms").toArray(), context->alarm());
    if (alarm.isEmpty()) {
        if (context->evicted() && context->metric() == metric
            && !context->direction(findItem(snapshot.value("points").toArray(), pointId), metric).isEmpty()) {
            return QStringLiteral("该指标本次异常已超出告警保留范围");
        }
        return {};
    }
    if (alarm.value("pointId").toString() != pointId) {
        return QStringLiteral("所选事件位于 %1，当前趋势显示 %2")
            .arg(pointName(snapshot, alarm.value("pointId").toString()), pointName(snapshot, pointId));
    }
    if (alarm.value("metric").toString() != metric) {
        return QStringLiteral("所选事件为%1，当前趋势显示%2，请切换指标查看")
            .arg(alarmType(alarm.value("metric").toString(), alarm.value("direction").toString()),
                 metricCaption(metric));
    }
    const QDateTime trigger = parsedTime(alarm.value("observedAt"));
    for (const auto &value : findItem(snapshot.value("points").toArray(), pointId).value("trend").toArray()) {
        if (parsedTime(value.toObject().value("observedAt")) == trigger)
            return QStringLiteral("已定位所选事件 %1")
                .arg(localTime(alarm.value("observedAt").toString(), "MM-dd HH:mm:ss"));
    }
    return rangeHint();
}

void styleProperty(QWidget *widget, const char *name, const QVariant &value)
{
    if (widget->property(name) == value) return;
    widget->setProperty(name, value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void makePointList(MonitoringService *service, MonitoringContext *context, QWidget *card,
                   QVBoxLayout *layout, std::function<void()> &refresh)
{
    struct Row {
        QWidget *frame = nullptr;
        QPushButton *name = nullptr;
        QPushButton *temperature = nullptr;
        QPushButton *humidity = nullptr;
        QLabel *pending = nullptr;
    };
    auto *container = new QWidget(card);
    container->setObjectName(QStringLiteral("monitoringPointRows"));
    auto *rows = new QVBoxLayout(container);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(6);
    layout->addWidget(container);
    auto *empty = new QLabel(QStringLiteral("等待监测数据"), card);
    empty->setObjectName(QStringLiteral("pointEmpty"));
    empty->setAlignment(Qt::AlignCenter);
    empty->setMinimumHeight(60);
    layout->addWidget(empty);
    const auto widgets = std::make_shared<QHash<QString, Row>>();
    const auto metricButton = [](QPushButton *button, const QString &pointId, const QString &metric,
                                 const QString &caption) {
        button->setObjectName(QStringLiteral("pointMetric"));
        button->setProperty("pointId", pointId);
        button->setProperty("metric", metric);
        button->setText(caption);
        button->setProperty("abnormal", false);
        button->setAccessibleName(caption);
    };
    refresh = [service, context, container, empty, rows, widgets, metricButton]() {
        const QJsonObject snapshot = service->snapshot();
        const QJsonArray points = snapshot.value("points").toArray();
        const bool hasData = !points.isEmpty();
        container->setVisible(hasData);
        empty->setVisible(!hasData);
        QSet<QString> ids;
        for (const QJsonValue &value : points) {
            const QJsonObject point = value.toObject();
            const QString id = point.value("id").toString();
            ids.insert(id);
            Row &row = (*widgets)[id];
            if (!row.frame) {
                row.frame = new QWidget(container);
                row.frame->setObjectName(QStringLiteral("monitoringPointRow"));
                row.frame->setAttribute(Qt::WA_StyledBackground, true);
                auto *column = new QVBoxLayout(row.frame);
                column->setContentsMargins(8, 7, 8, 7);
                column->setSpacing(5);
                auto *top = new QHBoxLayout;
                row.name = new QPushButton(row.frame);
                row.name->setObjectName(QStringLiteral("pointSelect"));
                row.name->setProperty("pointId", id);
                row.name->setCheckable(true);
                row.name->setToolTip(QStringLiteral("选择该监测点"));
                row.pending = new QLabel(row.frame);
                row.pending->setObjectName(QStringLiteral("pointPending"));
                row.pending->setProperty("pointId", id);
                row.pending->setTextFormat(Qt::PlainText);
                top->addWidget(row.name, 1);
                top->addWidget(row.pending);
                column->addLayout(top);
                auto *metrics = new QHBoxLayout;
                row.temperature = new QPushButton(row.frame);
                row.humidity = new QPushButton(row.frame);
                row.temperature->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                row.humidity->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
                metricButton(row.temperature, id, QStringLiteral("temperature"), QStringLiteral("温度"));
                metricButton(row.humidity, id, QStringLiteral("humidity"), QStringLiteral("湿度"));
                metrics->addWidget(row.temperature, 1);
                metrics->addWidget(row.humidity, 1);
                column->addLayout(metrics);
                rows->addWidget(row.frame);
                QObject::connect(row.name, &QPushButton::clicked, row.frame, [context, id]() {
                    context->selectPoint(id);
                });
                QObject::connect(row.temperature, &QPushButton::clicked, row.frame, [context, id]() {
                    context->selectMetric(id, QStringLiteral("temperature"));
                });
                QObject::connect(row.humidity, &QPushButton::clicked, row.frame, [context, id]() {
                    context->selectMetric(id, QStringLiteral("humidity"));
                });
            }
            row.name->setText(point.value("name").toString());
            row.name->setAccessibleName(QStringLiteral("选择监测点 %1").arg(point.value("name").toString()));
            {
                const QSignalBlocker blocker(row.name);
                row.name->setChecked(id == context->point());
            }
            styleProperty(row.name, "selected", id == context->point());
            styleProperty(row.frame, "selected", id == context->point());
            const auto updateMetric = [&](QPushButton *button, const QString &metric, const QString &caption) {
                const QString side = context->direction(point, metric);
                const bool abnormal = !side.isEmpty();
                const QString text = QStringLiteral("%1 %2 · %3")
                    .arg(caption, valueText(metric, point.value(metric).toDouble()),
                         abnormal ? QStringLiteral("越限 · ") + alarmType(metric, side)
                                  : QStringLiteral("正常"));
                button->setText(text);
                button->setToolTip(abnormal
                    ? QStringLiteral("定位 %1 %2 当前异常对应的告警").arg(point.value("name").toString(), caption)
                    : QStringLiteral("%1当前%2正常").arg(point.value("name").toString(), caption));
                button->setAccessibleName(text);
                button->setEnabled(abnormal);
                styleProperty(button, "abnormal", abnormal);
            };
            updateMetric(row.temperature, QStringLiteral("temperature"), QStringLiteral("温度"));
            updateMetric(row.humidity, QStringLiteral("humidity"), QStringLiteral("湿度"));
            const int count = context->pendingCount(id);
            row.pending->setText(QStringLiteral("待确认 %1").arg(count));
            row.pending->setToolTip(QStringLiteral("待确认数量仅统计当前保留的最近 50 条告警"));
            row.pending->setAccessibleName(QStringLiteral("%1 待确认告警 %2 条")
                .arg(point.value("name").toString()).arg(count));
            styleProperty(row.pending, "warning", count > 0);
        }
        for (auto it = widgets->begin(); it != widgets->end();) {
            if (ids.contains(it.key())) { ++it; continue; }
            it.value().frame->deleteLater();
            it = widgets->erase(it);
        }
    };
}

void makeAlarmList(MonitoringService *service, MonitoringContext *context, QWidget *card,
                   QVBoxLayout *layout, std::function<void()> &refresh)
{
    auto *controls = new QHBoxLayout;
    auto *scope = new QComboBox(card);
    scope->setObjectName(QStringLiteral("alarmScope"));
    scope->addItems({QStringLiteral("当前点"), QStringLiteral("全部点")});
    scope->setAccessibleName(QStringLiteral("告警列表范围"));
    auto *unacked = new QCheckBox(QStringLiteral("仅待确认"), card);
    unacked->setObjectName(QStringLiteral("alarmUnackedOnly"));
    unacked->setAccessibleName(QStringLiteral("仅显示待确认告警"));
    controls->addWidget(scope, 1);
    controls->addWidget(unacked);
    layout->addLayout(controls);
    auto *summary = new QLabel(card);
    summary->setObjectName(QStringLiteral("alarmSummary"));
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto *list = new PlaceholderList(QStringLiteral("暂无告警"), card);
    list->setObjectName(QStringLiteral("alarmRows"));
    list->setMinimumHeight(140);
    list->setAccessibleName(QStringLiteral("告警列表"));
    list->setWordWrap(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(list, 1);
    refresh = [service, context, scope, unacked, summary, list]() {
        const QJsonObject snapshot = service->snapshot();
        const bool scoped = scope->currentIndex() == 0;
        const bool pendingOnly = unacked->isChecked();
        const bool hasData = !snapshot.value("points").toArray().isEmpty();
        summary->setText(QStringLiteral("%1 · %2 · 保留最近 50 条")
            .arg(scope->currentText(),
                 pendingOnly ? QStringLiteral("仅待确认") : QStringLiteral("全部记录")));
        summary->setToolTip(QStringLiteral("待确认数量与统计仅覆盖当前保留的最近 50 条告警记录"));
        list->setPlaceholder(!hasData ? QStringLiteral("等待监测数据")
            : (pendingOnly ? QStringLiteral("当前范围没有待确认告警")
                           : (scoped ? QStringLiteral("当前点暂无告警") : QStringLiteral("暂无告警"))));

        QString anchorId;
        int anchorTop = 0;
        for (int index = 0; index < list->count(); ++index) {
            const QRect rect = list->visualItemRect(list->item(index));
            if (rect.bottom() >= 0) {
                anchorId = list->item(index)->data(Qt::UserRole).toString();
                anchorTop = rect.top();
                break;
            }
        }
        QList<QPair<QString, QJsonObject>> desired;
        for (const QJsonValue &value : snapshot.value("alarms").toArray()) {
            const QJsonObject alarm = value.toObject();
            if (scoped && alarm.value("pointId").toString() != context->point()) continue;
            if (pendingOnly && alarm.value("acknowledged").toBool()) continue;
            desired.append(qMakePair(alarm.value("id").toString(), alarm));
        }
        QSet<QString> desiredIds;
        for (const auto &entry : desired) desiredIds.insert(entry.first);
        QHash<QString, QListWidgetItem *> items;
        const QSignalBlocker blocker(list);
        for (int index = list->count() - 1; index >= 0; --index) {
            QListWidgetItem *item = list->item(index);
            const QString id = item->data(Qt::UserRole).toString();
            if (!desiredIds.contains(id)) delete list->takeItem(index);
            else items.insert(id, item);
        }
        for (int index = 0; index < desired.size(); ++index) {
            const QString id = desired.at(index).first;
            const QJsonObject alarm = desired.at(index).second;
            QListWidgetItem *item = items.value(id);
            if (!item) {
                item = new QListWidgetItem(list);
                item->setData(Qt::UserRole, id);
                items.insert(id, item);
            }
            const int current = list->row(item);
            if (current != index) list->insertItem(index, list->takeItem(current));
            const QString metric = alarm.value("metric").toString();
            const QString direction = alarm.value("direction").toString();
            const bool acknowledged = alarm.value("acknowledged").toBool();
            const bool confirming = service->isConfirming(id);
            const QString state = acknowledged ? QStringLiteral("已确认")
                : (confirming ? QStringLiteral("确认中…") : QStringLiteral("待确认"));
            const QString text = QStringLiteral("%1 · %2 · 触发 %3（%4 %5）\n%6 · %7 · %8")
                .arg(pointName(snapshot, alarm.value("pointId").toString()),
                     alarmType(metric, direction), valueText(metric, alarm.value(metric).toDouble()),
                     alarmRange(alarm), thresholdText(metric, alarm.value("threshold").toDouble()),
                     localTime(alarm.value("observedAt").toString(), "MM-dd HH:mm:ss"),
                     alarm.value("recoveredAt").isNull() ? QStringLiteral("持续异常") : QStringLiteral("已恢复"),
                     state);
            item->setText(text);
            item->setToolTip(QStringLiteral("告警 %1\n%2").arg(id, text));
            item->setForeground(acknowledged ? QBrush() : QBrush(QColor("#984607")));
        }
        list->relayout();
        int restoreScroll = -1;
        if (!anchorId.isEmpty()) {
            for (int index = 0; index < list->count(); ++index) {
                if (list->item(index)->data(Qt::UserRole).toString() != anchorId) continue;
                restoreScroll = list->verticalScrollBar()->value()
                    + list->visualItemRect(list->item(index)).top() - anchorTop;
                break;
            }
        }
        QListWidgetItem *selected = context->alarm().isEmpty()
            ? nullptr : items.value(context->alarm(), nullptr);
        if (selected) list->setCurrentItem(selected);
        else {
            list->clearSelection();
            list->setCurrentRow(-1);
        }
        if (list->count() == 0) list->setPlaceholder(pendingOnly
            ? QStringLiteral("当前范围没有待确认告警")
            : (hasData ? QStringLiteral("当前范围暂无告警") : QStringLiteral("等待监测数据")));
        else list->setPlaceholder(QString());
        if (restoreScroll >= 0) list->verticalScrollBar()->setValue(restoreScroll);
    };
    QObject::connect(scope, QOverload<int>::of(&QComboBox::currentIndexChanged), card,
                     [refresh](int) { refresh(); });
    QObject::connect(unacked, &QCheckBox::toggled, card, [refresh](bool) { refresh(); });
    QObject::connect(list, &QListWidget::currentItemChanged, card,
                     [context](QListWidgetItem *item, QListWidgetItem *) {
        if (item) context->selectAlarm(item->data(Qt::UserRole).toString());
    });
}

} // namespace

QWidget *makeMonitoringCard(const QString &type, const QString &title,
                            MonitoringService *service, QWidget *parent)
{
    QWidget *card = new QWidget(parent);
    auto *layout = new QVBoxLayout(card);
    initializeCard(card, layout, type, title);
    auto *status = new QLabel(card);
    status->setWordWrap(true);
    status->setObjectName(QStringLiteral("cardStatus"));
    status->setTextFormat(Qt::PlainText);
    auto *context = service->context();
    const auto point = [service, context]() {
        return findItem(service->snapshot().value("points").toArray(), context->point());
    };
    const auto alarm = [service, context]() {
        return findItem(service->snapshot().value("alarms").toArray(), context->alarm());
    };
    std::function<void()> refresh;

    if (type == QStringLiteral("MonitoringPointList")) {
        makePointList(service, context, card, layout, refresh);
    } else if (type == QStringLiteral("AlarmList")) {
        makeAlarmList(service, context, card, layout, refresh);
    } else if (type == QStringLiteral("EnvironmentTrend")) {
        auto *metric = new QComboBox(card);
        metric->setObjectName(QStringLiteral("trendMetric"));
        metric->addItems({QStringLiteral("温度 °C"), QStringLiteral("湿度 %")});
        metric->setAccessibleName(QStringLiteral("趋势指标"));
        auto *chart = new TrendChart(card);
        auto *pointLabel = new QLabel(card);
        pointLabel->setTextFormat(Qt::PlainText);
        pointLabel->setObjectName(QStringLiteral("pointLabel"));
        auto *hint = new QLabel(card);
        hint->setObjectName(QStringLiteral("trendHint"));
        hint->setTextFormat(Qt::PlainText);
        hint->setWordWrap(true);
        auto *sampleHint = new QLabel(card);
        sampleHint->setObjectName(QStringLiteral("trendSample"));
        sampleHint->setTextFormat(Qt::PlainText);
        sampleHint->setWordWrap(true);
        sampleHint->setText(QStringLiteral("悬停采样点可查看时间与数值"));
        sampleHint->setProperty("caption", true);
        auto *controls = new QHBoxLayout;
        controls->addWidget(pointLabel, 1);
        controls->addWidget(metric);
        layout->addLayout(controls);
        layout->addWidget(hint);
        layout->addWidget(chart, 1);
        layout->addWidget(sampleHint);
        chart->setHoverHandler([sampleHint](const QString &text) {
            sampleHint->setText(text.isEmpty() ? QStringLiteral("悬停采样点可查看时间与数值") : text);
        });
        refresh = [service, context, card, point, alarm, metric, chart, pointLabel, hint, sampleHint]() {
            const QJsonObject snapshot = service->snapshot();
            const QJsonObject selected = point();
            QString chosen = service->trendMetric(card);
            if (chosen != QStringLiteral("humidity")) chosen = QStringLiteral("temperature");
            {
                const QSignalBlocker blocker(metric);
                metric->setCurrentIndex(chosen == QStringLiteral("humidity") ? 1 : 0);
            }
            pointLabel->setText(selected.isEmpty() ? QStringLiteral("等待监测点")
                : QStringLiteral("%1 · %2趋势").arg(selected.value("name").toString(), metricCaption(chosen)));
            const QJsonObject limits = snapshot.value("thresholds").toObject().value(chosen).toObject();
            const QJsonObject selectedAlarm = alarm();
            chart->setState(selected.value("trend").toArray(), chosen, limits, selected, selectedAlarm);
            const QString hintText = trendEventHint(service, context, chosen, selected.value("id").toString());
            hint->setText(hintText);
            hint->setVisible(!hintText.isEmpty());
            const bool warning = hintText == rangeHint()
                || hintText.contains(QStringLiteral("超出"))
                || hintText.contains(QStringLiteral("切换指标"));
            styleProperty(hint, "warning", warning);
            if (selected.isEmpty()) {
                sampleHint->setText(QStringLiteral("等待监测数据"));
            } else if (hintText.isEmpty()) {
                sampleHint->setText(QStringLiteral("悬停采样点可查看时间与数值"));
            }
        };
        QObject::connect(metric, QOverload<int>::of(&QComboBox::currentIndexChanged), card,
                         [service, card](int index) {
            service->setTrendMetric(card, index == 1 ? QStringLiteral("humidity")
                                                     : QStringLiteral("temperature"));
        });
    } else if (type == QStringLiteral("EnvironmentOverview")) {
        auto *location = new QLabel(card);
        location->setObjectName(QStringLiteral("pointLabel"));
        location->setTextFormat(Qt::PlainText);
        layout->addWidget(location);
        auto *metrics = new QHBoxLayout;
        metrics->setSpacing(8);
        const auto metricTile = [card, metrics](const QString &name, const QString &caption) {
            auto *tile = new QPushButton(card);
            tile->setObjectName(name);
            tile->setProperty("metric", name);
            tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            tile->setMinimumHeight(96);
            tile->setAccessibleName(caption);
            metrics->addWidget(tile, 1);
            return tile;
        };
        auto *temperature = metricTile(QStringLiteral("temperature"), QStringLiteral("温度"));
        auto *humidity = metricTile(QStringLiteral("humidity"), QStringLiteral("湿度"));
        layout->addLayout(metrics, 1);
        auto *alarms = new QLabel(card);
        alarms->setObjectName(QStringLiteral("alarmCount"));
        alarms->setTextFormat(Qt::PlainText);
        layout->addWidget(alarms);
        const auto updateTile = [](QPushButton *tile, const QString &metric, const QJsonObject &point,
                                   const QJsonObject &selectedAlarm, MonitoringContext *context) {
            const bool known = !point.isEmpty() && point.value(metric).isDouble();
            const QString caption = metricCaption(metric);
            if (!known) {
                tile->setText(QStringLiteral("%1\n—\n等待数据").arg(caption));
                tile->setProperty("abnormal", false);
                tile->setEnabled(false);
                tile->setAccessibleName(QStringLiteral("%1 等待数据").arg(caption));
                return;
            }
            const QString side = context->direction(point, metric);
            const bool abnormal = !side.isEmpty();
            const QString current = valueText(metric, point.value(metric).toDouble());
            const QString state = abnormal
                ? QStringLiteral("越限 · ") + alarmType(metric, side) : QStringLiteral("正常");
            QString text = QStringLiteral("%1\n%2\n%3").arg(caption, current, state);
            if (!selectedAlarm.isEmpty()
                && selectedAlarm.value("pointId").toString() == point.value("id").toString()
                && selectedAlarm.value("metric").toString() == metric) {
                text += QStringLiteral("\n选中事件 %1 · %2")
                    .arg(valueText(metric, selectedAlarm.value(metric).toDouble()),
                         selectedAlarm.value("recoveredAt").isNull()
                             ? QStringLiteral("持续异常") : QStringLiteral("已恢复"));
            }
            tile->setText(text);
            tile->setToolTip(abnormal
                ? QStringLiteral("当前%1越限，点击定位对应告警").arg(caption)
                : QStringLiteral("当前%1正常").arg(caption));
            tile->setAccessibleName(text);
            tile->setEnabled(true);
            tile->setProperty("abnormal", abnormal);
            tile->setProperty("selectedMetric", context->metric() == metric);
        };
        refresh = [service, context, point, alarm, location, temperature, humidity, alarms, updateTile]() {
            const QJsonObject snapshot = service->snapshot();
            const QJsonObject selected = point();
            const QJsonObject selectedAlarm = alarm();
            location->setText(selected.isEmpty() ? QStringLiteral("暂无环境数据")
                : QStringLiteral("%1 · 当前环境").arg(selected.value("name").toString()));
            updateTile(temperature, QStringLiteral("temperature"), selected, selectedAlarm, context);
            updateTile(humidity, QStringLiteral("humidity"), selected, selectedAlarm, context);
            const int count = selected.isEmpty() ? 0 : context->pendingCount(selected.value("id").toString());
            alarms->setText(selected.isEmpty() ? QStringLiteral("等待告警数据")
                : QStringLiteral("当前点待确认告警 %1 条").arg(count));
            alarms->setToolTip(QStringLiteral("待确认数量仅统计当前保留的最近 50 条告警"));
            alarms->setAccessibleName(selected.isEmpty() ? QStringLiteral("等待告警数据")
                : QStringLiteral("%1 待确认告警 %2 条").arg(selected.value("name").toString()).arg(count));
            styleProperty(alarms, "warning", count > 0);
        };
        auto *contextPtr = context;
        QObject::connect(temperature, &QPushButton::clicked, card,
                         [contextPtr]() { contextPtr->selectMetric(QStringLiteral("temperature")); });
        QObject::connect(humidity, &QPushButton::clicked, card,
                         [contextPtr]() { contextPtr->selectMetric(QStringLiteral("humidity")); });
        // Re-evaluate button styling after each refresh below.
        card->setProperty("a2uiOverview", true);
    } else {
        auto *heading = new QLabel(card);
        heading->setObjectName(QStringLiteral("pointLabel"));
        heading->setTextFormat(Qt::PlainText);
        heading->setWordWrap(true);
        layout->addWidget(heading);
        auto *basis = new QLabel(card);
        basis->setObjectName(QStringLiteral("alarmBasis"));
        basis->setWordWrap(true);
        basis->setTextFormat(Qt::PlainText);
        layout->addWidget(basis);
        auto *observed = new QLabel(card);
        observed->setObjectName(QStringLiteral("alarmObserved"));
        observed->setTextFormat(Qt::PlainText);
        layout->addWidget(observed);
        auto *recovery = new QLabel(card);
        recovery->setObjectName(QStringLiteral("alarmRecovery"));
        recovery->setWordWrap(true);
        recovery->setTextFormat(Qt::PlainText);
        layout->addWidget(recovery);
        auto *current = new QLabel(card);
        current->setObjectName(QStringLiteral("alarmCurrent"));
        current->setWordWrap(true);
        current->setTextFormat(Qt::PlainText);
        layout->addWidget(current);
        auto *ack = new QLabel(card);
        ack->setObjectName(QStringLiteral("alarmAcknowledgement"));
        ack->setTextFormat(Qt::PlainText);
        layout->addWidget(ack);
        auto *button = new QPushButton(QStringLiteral("确认告警"), card);
        button->setProperty("primary", true);
        layout->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, card, [service, context]() { service->acknowledge(context->alarm()); });
        refresh = [service, context, point, alarm, heading, basis, observed, recovery, current, ack, button]() {
            const QJsonObject snapshot = service->snapshot();
            const QJsonObject selected = alarm();
            const QJsonObject pointObject = point();
            const bool hasData = !snapshot.value("points").toArray().isEmpty();
            const QString id = selected.value("id").toString();
            const bool acknowledged = selected.value("acknowledged").toBool();
            const bool confirming = !id.isEmpty() && service->isConfirming(id);
            if (!hasData) {
                heading->setText(QStringLiteral("等待监测数据"));
                basis->setText(QStringLiteral("尚未收到有效快照，无法显示告警依据。"));
                observed->clear();
                recovery->clear();
                current->clear();
                ack->setText(QStringLiteral("未知"));
                button->setEnabled(false);
                button->setText(QStringLiteral("确认告警"));
                return;
            }
            if (selected.isEmpty()) {
                if (context->evicted()) {
                    heading->setText(QStringLiteral("所选记录已超出保留范围"));
                    basis->setText(context->metric().isEmpty()
                        ? QStringLiteral("所选告警已被移出最近 50 条历史，无法继续确认。")
                        : QStringLiteral("当前%1异常对应的告警不在保留的 50 条历史中，已定位趋势，可切换指标查看。")
                              .arg(metricCaption(context->metric())));
                } else {
                    heading->setText(QStringLiteral("当前点暂无告警"));
                    basis->setText(QStringLiteral("没有可查看或确认的告警记录。"));
                }
                observed->clear();
                recovery->clear();
                current->clear();
                ack->setText(QStringLiteral("—"));
                button->setEnabled(false);
                button->setText(QStringLiteral("确认告警"));
                return;
            }
            const QString metric = selected.value("metric").toString();
            const QString direction = selected.value("direction").toString();
            heading->setText(QStringLiteral("告警 %1 · %2 · %3")
                .arg(id, pointName(snapshot, selected.value("pointId").toString()),
                     alarmType(metric, direction)));
            basis->setText(triggerBasis(selected));
            observed->setText(QStringLiteral("触发时间 %1")
                .arg(localTime(selected.value("observedAt").toString(), "MM-dd HH:mm:ss")));
            recovery->setText(selected.value("recoveredAt").isNull()
                ? QStringLiteral("持续异常 · 尚未恢复")
                : QStringLiteral("已恢复 · 恢复时间 %1")
                      .arg(localTime(selected.value("recoveredAt").toString(), "MM-dd HH:mm:ss")));
            if (pointObject.isEmpty() || !pointObject.value(metric).isDouble()) {
                current->setText(QStringLiteral("当前读数 —"));
            } else {
                const QString side = context->direction(pointObject, metric);
                current->setText(QStringLiteral("当前读数 %1 · %2")
                    .arg(valueText(metric, pointObject.value(metric).toDouble()),
                         side.isEmpty() ? QStringLiteral("正常") : QStringLiteral("越限")));
            }
            const QString state = acknowledged ? QStringLiteral("已确认")
                : (confirming ? QStringLiteral("确认中…") : QStringLiteral("待确认"));
            ack->setText(QStringLiteral("确认状态：") + state);
            styleProperty(ack, "acknowledged", acknowledged);
            button->setText(confirming ? QStringLiteral("确认中…") : QStringLiteral("确认告警"));
            button->setEnabled(!acknowledged && !confirming);
        };
    }

    layout->addWidget(status);
    const auto update = [service, status, refresh]() {
        const QString text = service->status();
        status->setText(text);
        styleProperty(status, "warning", text.contains(QStringLiteral("失败"))
            || text.contains(QStringLiteral("过期")));
        refresh();
    };
    QObject::connect(service, &MonitoringService::changed, card, update);
    QObject::connect(context, &MonitoringContext::selectionChanged, card, update);
    service->subscribe(card, type);
    update();
    return card;
}

bool registerMonitoringWidgets(WidgetRegistry &registry, MonitoringService *service, QString *error)
{
    if (!service) return false;
    const QMap<QString, QString> titles = {
        {"MonitoringPointList", QStringLiteral("监测点")},
        {"EnvironmentOverview", QStringLiteral("环境概览")},
        {"EnvironmentTrend", QStringLiteral("环境趋势")},
        {"AlarmList", QStringLiteral("告警列表")},
        {"AlarmDetail", QStringLiteral("告警详情")}
    };
    for (auto item = titles.constBegin(); item != titles.constEnd(); ++item) {
        const QString type = item.key(), title = item.value();
        if (!registry.registerFactory(type, [service, type, title](QWidget *parent) {
            return makeMonitoringCard(type, title, service, parent);
        }, error)) return false;
    }
    return true;
}
}
