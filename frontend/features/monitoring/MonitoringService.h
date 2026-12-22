#pragma once
#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QPointer>
#include <QSet>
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
    void selectPoint(const QString &id);
    void selectAlarm(const QString &id);
    void reconcile(const QJsonObject &snapshot);
signals:
    void selectionChanged();
private:
    QString point_;
    QString alarm_;
};

class MonitoringService : public QObject
{
    Q_OBJECT
public:
    explicit MonitoringService(const QUrl &baseUrl, QObject *parent = nullptr);
    void subscribe(QObject *consumer);
    QJsonObject snapshot() const { return snapshot_; }
    QString status() const { return status_; }
    bool isConfirming(const QString &id) const { return pending_.contains(id); }
    void acknowledge(const QString &id);
    MonitoringContext *context() { return &context_; }
signals:
    void changed();
private:
    void refresh();
    void send(const QString &path, const QString &alarmId = QString());
    QUrl baseUrl_;
    QNetworkAccessManager *network_;
    QTimer *timer_;
    QPointer<QNetworkReply> query_;
    MonitoringContext context_;
    QSet<QObject *> consumers_;
    QSet<QString> pending_;
    QJsonObject snapshot_;
    QString status_;
    bool configured_;
};
}
