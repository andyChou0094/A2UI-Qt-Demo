#pragma once
#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QPointer>
#include <QSet>
#include <QHash>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace a2ui {

class MonitoringContext : public QObject
{
    Q_OBJECT
public:
    explicit MonitoringContext(QObject *parent = nullptr) : QObject(parent) {}
    QString point() const { return point_; }
    QString alarm() const { return alarm_; }
    QString metric() const { return metric_; }
    bool evicted() const { return evicted_; }
    int pendingCount(const QString &point) const;
    QString direction(const QJsonObject &point, const QString &metric) const;
    void selectMetric(const QString &metric);
    void selectMetric(const QString &pointId, const QString &metric);
    void selectPoint(const QString &id);
    void selectAlarm(const QString &id);
    void reconcile(const QJsonObject &snapshot, bool detailOnly = false);
signals:
    void selectionChanged();
    void activated();
private:
    void choose(const QJsonObject &alarm);
    void chooseDefault(bool allPoints);
    void locateMetric(const QString &pointId, const QString &metric);
    QJsonObject snapshot_;
    QString metric_;
    bool explicitPoint_ = false;
    bool evicted_ = false;
    QString point_;
    QString alarm_;
};

class MonitoringService : public QObject
{
    Q_OBJECT
public:
    explicit MonitoringService(const QUrl &baseUrl, QObject *parent = nullptr);
    void subscribe(QObject *consumer, const QString &type = {});
    void setTrendMetric(QObject *consumer, const QString &metric);
    QString trendMetric(QObject *consumer) const { return trends_.value(consumer); }
    int trendCount() const { return trends_.size(); }
    bool displaysMetric(const QString &metric) const { return trends_.values().contains(metric); }
    QJsonObject snapshot() const { return snapshot_; }
    QString status() const { return status_; }
    bool hasData() const { return !snapshot_.value("points").toArray().isEmpty(); }
    bool isConfirming(const QString &id) const { return pending_.contains(id); }
    void acknowledge(const QString &id);
    MonitoringContext *context() { return &context_; }
signals:
    void changed();
private:
    void refresh();
    void send(const QString &path, const QString &alarmId = QString());
    void followSelection();
    QUrl baseUrl_;
    QNetworkAccessManager *network_;
    QTimer *timer_;
    QPointer<QNetworkReply> query_;
    MonitoringContext context_;
    QHash<QObject *, QString> consumers_;
    QHash<QObject *, QString> trends_;
    QSet<QString> pending_;
    QJsonObject snapshot_;
    QString status_;
    bool configured_;
};
}
