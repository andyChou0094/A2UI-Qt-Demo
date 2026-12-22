#include "MonitoringRegistration.h"
#include "MonitoringService.h"
#include "WidgetRegistry.h"
#include "DemoCard.h"
#include <QComboBox>
#include <QDateTime>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>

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

class TrendChart : public QWidget
{
public:
    explicit TrendChart(QWidget *parent) : QWidget(parent) { setMinimumSize(160, 120); }
    void setSamples(const QJsonArray &samples, bool humidity)
    {
        samples_ = samples;
        humidity_ = humidity;
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRect chart = rect().adjusted(32, 12, -12, -26);
        painter.setPen(QColor("#C2CFD7"));
        painter.drawRect(chart);
        const double maximum = humidity_ ? 100.0 : 40.0;
        painter.setPen(QColor("#192E3B"));
        painter.drawText(0, 13, QString::number(maximum));
        painter.drawText(12, chart.bottom(), QStringLiteral("0"));
        painter.drawText(0, height()-5, humidity_ ? QStringLiteral("湿度 %") : QStringLiteral("温度 °C"));
        if (samples_.isEmpty()) {
            painter.drawText(chart, Qt::AlignCenter, QStringLiteral("暂无趋势"));
            return;
        }
        const QString endTime = localTime(samples_.last().toObject().value("observedAt").toString(), "HH:mm:ss");
        painter.drawText(QRect(chart.left(), chart.bottom()+4, chart.width(), 20),
                         Qt::AlignRight | Qt::AlignVCenter, endTime);
        QPolygonF line;
        for (int index = 0; index < samples_.size(); ++index) {
            const double value = samples_[index].toObject().value(humidity_ ? "humidity" : "temperature").toDouble();
            line << QPointF(chart.left() + chart.width() * index / qMax(1, samples_.size()-1),
                            chart.bottom() - chart.height() * value / maximum);
        }
        painter.setPen(QPen(QColor("#276C8A"), 2));
        painter.drawPolyline(line);
        for (const QPointF &point : line) painter.drawPoint(point);
    }
private:
    QJsonArray samples_;
    bool humidity_ = false;
};

QWidget *makeMonitoringCard(const QString &type, const QString &title,
                            MonitoringService *service, QWidget *parent)
{
    QWidget *card = new QWidget(parent);
    auto *layout = new QVBoxLayout(card);
    initializeCard(card, layout, type, title);
    auto *status = new QLabel(card);
    status->setWordWrap(true);
    auto *context = service->context();
    const auto point = [service, context]() {
        return findItem(service->snapshot().value("points").toArray(), context->point());
    };
    const auto alarm = [service, context]() {
        return findItem(service->snapshot().value("alarms").toArray(), context->alarm());
    };
    std::function<void()> refresh;

    if (type == QStringLiteral("MonitoringPointList") || type == QStringLiteral("AlarmList")) {
        const bool points = type == QStringLiteral("MonitoringPointList");
        auto *list = new QListWidget(card);
        list->setMinimumHeight(100);
        layout->addWidget(list);
        QObject::connect(list, &QListWidget::currentItemChanged, card,
            [context, points](QListWidgetItem *item, QListWidgetItem *) {
                if (!item) return;
                if (points) context->selectPoint(item->data(Qt::UserRole).toString());
                else context->selectAlarm(item->data(Qt::UserRole).toString());
            });
        refresh = [service, context, points, list]() {
            const QSignalBlocker blocker(list);
            list->clear();
            for (const QJsonValue &value : service->snapshot().value(points ? "points" : "alarms").toArray()) {
                const QJsonObject item = value.toObject();
                const QString id = item.value("id").toString();
                const QString text = points ? item.value("name").toString()
                    : QStringLiteral("告警 %1 · %2 · %3")
                        .arg(id, pointName(service->snapshot(), item.value("pointId").toString()),
                             item.value("acknowledged").toBool() ? QStringLiteral("已确认") : QStringLiteral("待确认"));
                auto *row = new QListWidgetItem(text, list);
                row->setData(Qt::UserRole, id);
                if (id == (points ? context->point() : context->alarm())) list->setCurrentItem(row);
            }
        };
    } else if (type == QStringLiteral("EnvironmentTrend")) {
        auto *metric = new QComboBox(card);
        metric->addItems({QStringLiteral("温度 °C"), QStringLiteral("湿度 %")});
        auto *chart = new TrendChart(card);
        auto *pointLabel = new QLabel(card);
        layout->addWidget(pointLabel);
        layout->addWidget(metric);
        layout->addWidget(chart);
        refresh = [point, pointLabel, chart, metric]() {
            const auto selected = point();
            pointLabel->setText(selected.value("name").toString(QStringLiteral("等待监测点")));
            chart->setSamples(selected.value("trend").toArray(), metric->currentIndex() == 1);
        };
        QObject::connect(metric, QOverload<int>::of(&QComboBox::currentIndexChanged), card,
                         [refresh](int) { refresh(); });
    } else if (type == QStringLiteral("EnvironmentOverview")) {
        auto *values = new QLabel(card);
        values->setWordWrap(true);
        layout->addWidget(values);
        refresh = [point, service, values]() {
            const QJsonObject selected = point();
            int count = 0;
            for (const QJsonValue &value : service->snapshot().value("alarms").toArray())
                if (!value.toObject().value("acknowledged").toBool()) ++count;
            values->setText(selected.isEmpty() ? QStringLiteral("暂无环境数据")
                : QStringLiteral("%1\n温度：%2 °C\n湿度：%3 %\n待确认告警：%4")
                    .arg(selected.value("name").toString()).arg(selected.value("temperature").toDouble())
                    .arg(selected.value("humidity").toDouble()).arg(count));
        };
    } else {
        auto *detail = new QLabel(card);
        detail->setWordWrap(true);
        auto *button = new QPushButton(QStringLiteral("确认告警"), card);
        button->setProperty("primary", true);
        layout->addWidget(detail);
        layout->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, card, [service, context]() { service->acknowledge(context->alarm()); });
        refresh = [alarm, service, detail, button]() {
            const QJsonObject selected = alarm();
            const QString id = selected.value("id").toString();
            const bool acknowledged = selected.value("acknowledged").toBool();
            detail->setText(selected.isEmpty() ? QStringLiteral("暂无告警")
                : QStringLiteral("编号 %1 · %2\n阈值事件：%3 °C\n%4\n%5")
                    .arg(id, pointName(service->snapshot(), selected.value("pointId").toString())).arg(selected.value("temperature").toDouble())
                    .arg(localTime(selected.value("observedAt").toString(), "MM-dd HH:mm:ss"),
                         acknowledged ? QStringLiteral("已确认") : QStringLiteral("待确认")));
            button->setEnabled(!selected.isEmpty() && !acknowledged && !service->isConfirming(id));
        };
    }

    if (type == QStringLiteral("EnvironmentOverview") || type == QStringLiteral("AlarmDetail"))
        layout->addStretch(1);
    layout->addWidget(status);
    const auto update = [service, status, refresh]() {
        status->setText(service->status());
        refresh();
    };
    QObject::connect(service, &MonitoringService::changed, card, update);
    QObject::connect(context, &MonitoringContext::selectionChanged, card, update);
    service->subscribe(card);
    update();
    return card;
}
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
