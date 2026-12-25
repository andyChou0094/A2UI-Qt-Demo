#include "MonitoringService.h"
#include <QHostAddress>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QTimer>
#include <QtMath>
#include <cmath>

namespace {

bool validObservation(const QJsonObject &sample)
{
    return sample.value("temperature").isDouble() && qIsFinite(sample.value("temperature").toDouble())
        && sample.value("humidity").isDouble() && qIsFinite(sample.value("humidity").toDouble())
        && sample.value("humidity").toDouble() >= 0 && sample.value("humidity").toDouble() <= 100
        && QDateTime::fromString(sample.value("observedAt").toString(), Qt::ISODate).isValid();
}

QDateTime timestamp(const QJsonValue &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODate);
}

QString outside(const QJsonObject &limits, double value)
{
    if (value >= limits.value("high").toDouble()) return "high";
    if (value <= limits.value("low").toDouble()) return "low";
    return {};
}

bool validSnapshot(const QJsonObject &snapshot)
{
    const auto revision = snapshot.value("revision");
    if (snapshot.value("instanceId").toString().isEmpty() || !revision.isDouble()
        || !qIsFinite(revision.toDouble()) || revision.toDouble() < 1
        || revision.toDouble() > 9007199254740991.0
        || revision.toDouble() != std::floor(revision.toDouble())
        || !QDateTime::fromString(snapshot.value("observedAt").toString(), Qt::ISODate).isValid()
        || !snapshot.value("points").isArray() || !snapshot.value("alarms").isArray()) {
        return false;
    }
    const auto thresholds = snapshot.value("thresholds").toObject();
    const auto observed = timestamp(snapshot.value("observedAt"));
    for (const QString &metric : {QStringLiteral("temperature"), QStringLiteral("humidity")}) {
        const auto limits = thresholds.value(metric).toObject();
        const double low = limits.value("low").toDouble(qQNaN());
        const double high = limits.value("high").toDouble(qQNaN());
        if (!qIsFinite(low) || !qIsFinite(high) || low >= high
            || (metric == "humidity" && (low < 0 || high > 100))) return false;
    }
    const auto points = snapshot.value("points").toArray();
    const auto alarms = snapshot.value("alarms").toArray();
    if (points.isEmpty() || points.size() > 3 || alarms.size() > 50) return false;
    QHash<QString, QJsonObject> pointIds;
    QHash<QString, QHash<qint64, QJsonObject>> samplesByPoint;
    for (const QJsonValue &value : points) {
        const auto point = value.toObject();
        const QString id = point.value("id").toString();
        if (id.isEmpty() || pointIds.contains(id) || point.value("name").toString().isEmpty()
            || !validObservation(point) || !point.value("trend").isArray()) return false;
        pointIds.insert(id, point);
        const auto trend = point.value("trend").toArray();
        if (trend.isEmpty() || trend.size() > 60 || timestamp(point.value("observedAt")) != observed) return false;
        QDateTime previous;
        QHash<qint64, QJsonObject> samples;
        for (const auto &sampleValue : trend) {
            const auto sample = sampleValue.toObject();
            const auto time = timestamp(sample.value("observedAt"));
            if (!validObservation(sample) || (previous.isValid() && time <= previous)) return false;
            previous = time;
            samples.insert(time.toMSecsSinceEpoch(), sample);
        }
        const auto last = trend.last().toObject();
        if (previous != observed || last.value("temperature") != point.value("temperature")
            || last.value("humidity") != point.value("humidity")) return false;
        samplesByPoint.insert(id, samples);
    }
    QSet<QString> alarmIds;
    QSet<QString> activeKeys;
    QDateTime latest = observed;
    for (const auto &value : alarms) {
        const auto alarm = value.toObject();
        const QString id = alarm.value("id").toString();
        const QString pointId = alarm.value("pointId").toString();
        const QString metric = alarm.value("metric").toString();
        const auto limits = thresholds.value(metric).toObject();
        const QString direction = alarm.value("direction").toString();
        const auto point = pointIds.value(pointId);
        const auto trigger = timestamp(alarm.value("observedAt"));
        const auto recovered = alarm.value("recoveredAt");
        if (id.isEmpty() || alarmIds.contains(id) || point.isEmpty()
            || !alarm.value("acknowledged").isBool() || !validObservation(alarm)
            || (metric != "temperature" && metric != "humidity")
            || (direction != "low" && direction != "high")
            || outside(limits, alarm.value(metric).toDouble()) != direction
            || limits.value(direction) != alarm.value("threshold") || trigger > latest) return false;
        const auto samples = samplesByPoint.value(pointId);
        if (samples.contains(trigger.toMSecsSinceEpoch())) {
            const auto sample = samples.value(trigger.toMSecsSinceEpoch());
            if (sample.value("temperature") != alarm.value("temperature")
                || sample.value("humidity") != alarm.value("humidity")) return false;
        }
        if (recovered.isNull()) {
            if (outside(limits, point.value(metric).toDouble()) != direction) return false;
            const QString key = pointId + QLatin1Char('|') + metric + QLatin1Char('|') + direction;
            if (activeKeys.contains(key)) return false;
            activeKeys.insert(key);
        } else {
            const auto end = timestamp(recovered);
            if (!end.isValid() || end <= trigger || end > observed) return false;
        }
        latest = trigger;
        alarmIds.insert(id);
    }
    return true;
}
}

namespace a2ui {

int MonitoringContext::pendingCount(const QString &point) const
{
    int count = 0;
    for (const auto &row : snapshot_.value("alarms").toArray())
        if (row.toObject().value("pointId") == point && !row.toObject().value("acknowledged").toBool()) ++count;
    return count;
}

QString MonitoringContext::direction(const QJsonObject &point, const QString &metric) const
{
    if (point.isEmpty() || !point.value(metric).isDouble()) return {};
    return outside(snapshot_.value("thresholds").toObject().value(metric).toObject(), point.value(metric).toDouble());
}

void MonitoringContext::choose(const QJsonObject &alarm)
{
    const QString id = alarm.value("pointId").toString();
    if (!id.isEmpty()) point_ = id;
    alarm_ = alarm.value("id").toString();
    metric_ = alarm.value("metric").toString();
    evicted_ = false;
}

void MonitoringContext::chooseDefault(bool allPoints)
{
    QJsonObject best;
    for (const auto &value : snapshot_.value("alarms").toArray()) {
        const auto row = value.toObject();
        if (!allPoints && row.value("pointId") != point_) continue;
        if (best.isEmpty()) best = row;
        if (!row.value("acknowledged").toBool()) {
            best = row;
            break;
        }
    }
    choose(best);
}

void MonitoringContext::selectPoint(const QString &id)
{
    for (const auto &value : snapshot_.value("points").toArray()) {
        if (value.toObject().value("id") != id) continue;
        explicitPoint_ = true;
        if (point_ != id || alarm_.isEmpty()) {
            point_ = id;
            chooseDefault(false);
        }
        emit activated();
        emit selectionChanged();
        return;
    }
}

void MonitoringContext::selectAlarm(const QString &id)
{
    for (const auto &value : snapshot_.value("alarms").toArray()) {
        if (value.toObject().value("id") != id) continue;
        explicitPoint_ = true;
        choose(value.toObject());
        emit activated();
        emit selectionChanged();
        return;
    }
}

void MonitoringContext::locateMetric(const QString &pointId, const QString &metric)
{
    for (const auto &value : snapshot_.value("points").toArray()) {
        const auto point = value.toObject();
        if (point.value("id") != pointId) continue;
        const QString side = direction(point, metric);
        if (side.isEmpty()) return;
        explicitPoint_ = true;
        point_ = pointId;
        for (const auto &item : snapshot_.value("alarms").toArray()) {
            const auto row = item.toObject();
            if (row.value("pointId") == pointId && row.value("metric") == metric
                && row.value("direction") == side && row.value("recoveredAt").isNull()) {
                choose(row);
                emit activated();
                emit selectionChanged();
                return;
            }
        }
        alarm_.clear();
        metric_ = metric;
        evicted_ = true;
        emit activated();
        emit selectionChanged();
        return;
    }
}

void MonitoringContext::selectMetric(const QString &metric)
{
    locateMetric(point_, metric);
}

void MonitoringContext::selectMetric(const QString &pointId, const QString &metric)
{
    locateMetric(pointId, metric);
}

void MonitoringContext::reconcile(const QJsonObject &snapshot, bool detailOnly)
{
    if (snapshot_.value("instanceId") != snapshot.value("instanceId")) {
        explicitPoint_ = false;
        point_.clear();
        alarm_.clear();
        metric_.clear();
        evicted_ = false;
    }
    snapshot_ = snapshot;
    const auto points = snapshot.value("points").toArray();
    bool valid = false;
    for (const auto &value : points) valid |= value.toObject().value("id") == point_;
    if (!valid) {
        point_ = points.isEmpty() ? QString() : points.first().toObject().value("id").toString();
        choose({});
    }
    if (!alarm_.isEmpty()) {
        for (const auto &row : snapshot.value("alarms").toArray()) {
            if (row.toObject().value("id") != alarm_) continue;
            metric_ = row.toObject().value("metric").toString(metric_);
            return;
        }
        choose({});
        evicted_ = true;
    } else if (!evicted_) {
        chooseDefault(detailOnly && !explicitPoint_);
    }
}

MonitoringService::MonitoringService(const QUrl &url, QObject *parent)
    : QObject(parent), baseUrl_(url), network_(new QNetworkAccessManager(this)),
      timer_(new QTimer(this)), context_(this), status_(QStringLiteral("等待模拟数据")),
      configured_(url.scheme() == QStringLiteral("http")
          && (QHostAddress(url.host()).isLoopback() || url.host() == QStringLiteral("localhost"))
          && url.userInfo().isEmpty() && url.query().isEmpty() && url.fragment().isEmpty())
{
    timer_->setInterval(2000);
    connect(timer_, &QTimer::timeout, this, &MonitoringService::refresh);
    connect(&context_, &MonitoringContext::activated, this, &MonitoringService::followSelection);
}

void MonitoringService::followSelection()
{
    if (trends_.size() != 1) return;
    const QString target = context_.metric();
    if (target.isEmpty()) return;
    QObject *consumer = trends_.keys().first();
    if (trends_.value(consumer) == target) return;
    trends_.insert(consumer, target);
    emit changed();
}

void MonitoringService::setTrendMetric(QObject *consumer, const QString &metric)
{
    if (!trends_.contains(consumer) || trends_.value(consumer) == metric) return;
    if (metric != QStringLiteral("temperature") && metric != QStringLiteral("humidity")) return;
    trends_.insert(consumer, metric);
    emit changed();
}

void MonitoringService::subscribe(QObject *consumer, const QString &type)
{
    if (!consumer || consumers_.contains(consumer)) return;
    consumers_.insert(consumer, type);
    if (type == QStringLiteral("EnvironmentTrend")) {
        const QString initial = trends_.isEmpty() && !context_.metric().isEmpty()
            ? context_.metric() : QStringLiteral("temperature");
        trends_.insert(consumer, initial);
    }
    connect(consumer, &QObject::destroyed, this, [this, consumer]() {
        consumers_.remove(consumer);
        if (trends_.remove(consumer)) QTimer::singleShot(0, this, &MonitoringService::changed);
        if (consumers_.isEmpty()) {
            timer_->stop();
            if (query_) {
                QNetworkReply *reply = query_.data();
                query_.clear();
                // Abort can synchronously emit finished. Detach first so a
                // consumer being destroyed cannot receive a new view update.
                disconnect(reply, nullptr, this, nullptr);
                reply->abort();
                reply->deleteLater();
            }
        }
    });
    if (!timer_->isActive()) {
        timer_->start();
        QTimer::singleShot(0, this, &MonitoringService::refresh);
    }
    if (type == QStringLiteral("EnvironmentTrend")) emit changed();
}

void MonitoringService::refresh()
{
    if (!query_ && !consumers_.isEmpty()) send(QStringLiteral("/api/monitoring/snapshot"));
}

void MonitoringService::acknowledge(const QString &id)
{
    if (id.isEmpty() || pending_.contains(id)) return;
    bool found = false;
    for (const QJsonValue &value : snapshot_.value("alarms").toArray()) {
        const auto alarm = value.toObject();
        if (alarm.value("id").toString() == id && !alarm.value("acknowledged").toBool()) found = true;
    }
    if (found) send(QStringLiteral("/api/monitoring/alarms/%1/acknowledge").arg(id), id);
}

void MonitoringService::send(const QString &path, const QString &alarmId)
{
    if (!configured_) {
        status_ = QStringLiteral("监测服务配置无效");
        emit changed();
        return;
    }
    QUrl url(baseUrl_);
    url.setPath(path);
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    const QString requestedInstance = snapshot_.value("instanceId").toString();
    if (!alarmId.isEmpty()) request.setRawHeader("X-A2UI-Monitoring-Instance", requestedInstance.toUtf8());
    QNetworkReply *reply = alarmId.isEmpty() ? network_->get(request) : network_->post(request, QByteArray());
    if (alarmId.isEmpty()) query_ = reply;
    else pending_.insert(alarmId);
    QTimer::singleShot(3000, reply, [reply]() { if (!reply->isFinished()) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, alarmId, requestedInstance]() {
        if (alarmId.isEmpty()) query_.clear();

        const QJsonObject next = QJsonDocument::fromJson(reply->readAll()).object();
        const QString currentInstance = snapshot_.value("instanceId").toString();
        const QString responseInstance = next.value("instanceId").toString();
        const bool obsolete = requestedInstance != currentInstance;
        if (!obsolete && !alarmId.isEmpty()) pending_.remove(alarmId);
        bool confirmed = alarmId.isEmpty();
        if (!confirmed) {
            for (const auto &value : next.value("alarms").toArray()) {
                const auto alarm = value.toObject();
                if (alarm.value("id").toString() == alarmId && alarm.value("acknowledged").toBool()) {
                    confirmed = true;
                    break;
                }
            }
        }
        if (!obsolete && reply->error() == QNetworkReply::NoError && validSnapshot(next)
            && confirmed && (alarmId.isEmpty() || responseInstance == requestedInstance)) {
            const bool restarted = responseInstance != currentInstance;
            if (restarted || next.value("revision").toDouble() > snapshot_.value("revision").toDouble() || next == snapshot_) {
                snapshot_ = next;
                const QString rawTime = next.value("observedAt").toString();
                const QDateTime observed = QDateTime::fromString(rawTime, Qt::ISODate);
                status_ = QStringLiteral("模拟数据 · %1").arg(observed.toLocalTime().toString("MM-dd HH:mm:ss"));
                if (restarted) pending_.clear();
                context_.reconcile(snapshot_, consumers_.size() == 1 && consumers_.values().first() == "AlarmDetail");
            }
        } else if (!obsolete && !consumers_.isEmpty()) {
            status_ = alarmId.isEmpty() ? QStringLiteral("监测查询失败 · 数据可能过期")
                                       : QStringLiteral("告警 %1 确认失败").arg(alarmId);
        }
        reply->deleteLater();
        if (!consumers_.isEmpty()) emit changed();
    });
    if (!consumers_.isEmpty()) emit changed();
}
}
