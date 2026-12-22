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
    const auto points = snapshot.value("points").toArray();
    const auto alarms = snapshot.value("alarms").toArray();
    if (points.isEmpty() || points.size() > 3 || alarms.size() > 50) return false;
    QSet<QString> pointIds;
    for (const QJsonValue &value : points) {
        const auto point = value.toObject();
        const QString id = point.value("id").toString();
        if (id.isEmpty() || pointIds.contains(id) || point.value("name").toString().isEmpty()
            || !validObservation(point) || !point.value("trend").isArray()) return false;
        pointIds.insert(id);
        const auto trend = point.value("trend").toArray();
        if (trend.size() > 60) return false;
        for (const auto &sample : trend) if (!validObservation(sample.toObject())) return false;
    }
    QSet<QString> alarmIds;
    for (const auto &value : alarms) {
        const auto alarm = value.toObject();
        const QString id = alarm.value("id").toString();
        if (id.isEmpty() || alarmIds.contains(id) || !pointIds.contains(alarm.value("pointId").toString())
            || !alarm.value("acknowledged").isBool() || !alarm.value("temperature").isDouble()
            || !qIsFinite(alarm.value("temperature").toDouble())
            || !QDateTime::fromString(alarm.value("observedAt").toString(), Qt::ISODate).isValid()) return false;
        alarmIds.insert(id);
    }
    return true;
}
}

namespace a2ui {

void MonitoringContext::selectPoint(const QString &id)
{
    if (point_ != id) {
        point_ = id;
        emit selectionChanged();
    }
}
void MonitoringContext::selectAlarm(const QString &id)
{
    if (alarm_ != id) {
        alarm_ = id;
        emit selectionChanged();
    }
}

void MonitoringContext::reconcile(const QJsonObject &snapshot)
{
    const QJsonArray points = snapshot.value("points").toArray();
    bool valid = false;
    for (const QJsonValue &value : points)
        valid |= value.toObject().value("id").toString() == point_;
    if (!valid) selectPoint(points.isEmpty() ? QString() : points.first().toObject().value("id").toString());
    const QJsonArray alarms = snapshot.value("alarms").toArray();
    QString recent;
    QString unconfirmed;
    valid = false;
    for (const QJsonValue &value : alarms) {
        const QJsonObject alarm = value.toObject();
        const QString id = alarm.value("id").toString();
        if (recent.isEmpty()) recent = id;
        if (unconfirmed.isEmpty() && !alarm.value("acknowledged").toBool()) unconfirmed = id;
        valid |= id == alarm_;
    }
    if (!valid) selectAlarm(unconfirmed.isEmpty() ? recent : unconfirmed);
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
}

void MonitoringService::subscribe(QObject *consumer)
{
    if (!consumer || consumers_.contains(consumer)) return;
    consumers_.insert(consumer);
    connect(consumer, &QObject::destroyed, this, [this, consumer]() {
        consumers_.remove(consumer);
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
        else pending_.remove(alarmId);
        const QJsonObject next = QJsonDocument::fromJson(reply->readAll()).object();
        const QString currentInstance = snapshot_.value("instanceId").toString();
        const QString responseInstance = next.value("instanceId").toString();
        const bool obsolete = requestedInstance != currentInstance && responseInstance != currentInstance;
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
            if (restarted || next.value("revision").toDouble() >= snapshot_.value("revision").toDouble()) {
                snapshot_ = next;
                const QString rawTime = next.value("observedAt").toString();
                const QDateTime observed = QDateTime::fromString(rawTime, Qt::ISODate);
                status_ = QStringLiteral("模拟数据 · %1").arg(observed.toLocalTime().toString("MM-dd HH:mm:ss"));
                if (restarted) context_.selectAlarm(QString());
                context_.reconcile(snapshot_);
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
