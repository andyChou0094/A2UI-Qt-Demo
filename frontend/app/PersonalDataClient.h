#pragma once

#include "CompositionClient.h"
#include <QJsonObject>
#include <QDateTime>
#include <QSet>
#include <functional>

class QNetworkAccessManager;
class QTimer;
class QNetworkReply;

namespace a2ui {

class PersonalDataClient : public QObject
{
    Q_OBJECT
public:
    using Callback = std::function<void(int, const QJsonObject &, const QString &)>;
    explicit PersonalDataClient(const CompositionClientConfig &config, QObject *parent = nullptr);

    void login(const QString &username, const QString &password, Callback callback);
    void registerAccount(const QString &username, const QString &password, Callback callback);
    void request(const QByteArray &method, const QString &path, const QJsonObject &body, Callback callback);
    void validateSurface(const QJsonObject &surface, Callback callback);
    void clear();
    void advanceContext();
    bool loggedIn() const { return !token_.isEmpty(); }
    QString username() const { return username_; }
    QString userId() const { return userId_; }

signals:
    void credentialsExpired();

private:
    void authenticate(const QString &path, int successStatus, const QString &username,
                      const QString &password, Callback callback);
    void send(const QByteArray &method, const QString &path, const QJsonObject &body,
              bool authenticated, Callback callback);
    void expire();
    void scheduleExpiry();

    CompositionClientConfig config_;
    QNetworkAccessManager *network_;
    QTimer *expiry_;
    QByteArray token_;
    QString username_;
    QString userId_;
    QDateTime expiresAt_;
    QSet<QNetworkReply *> pending_;
    quint64 context_ = 0;
};

}
