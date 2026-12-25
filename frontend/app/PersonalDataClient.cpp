#include "PersonalDataClient.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <climits>

namespace a2ui {

PersonalDataClient::PersonalDataClient(const CompositionClientConfig &config, QObject *parent)
    : QObject(parent), config_(config), network_(new QNetworkAccessManager(this)),
      expiry_(new QTimer(this))
{
    expiry_->setSingleShot(true);
    connect(expiry_, &QTimer::timeout, this, &PersonalDataClient::scheduleExpiry);
}

void PersonalDataClient::advanceContext()
{
    ++context_;
    const auto requests = pending_;
    for (QNetworkReply *reply : requests) reply->abort();
}

void PersonalDataClient::scheduleExpiry()
{
    const qint64 remaining = QDateTime::currentDateTimeUtc().msecsTo(expiresAt_);
    if (remaining <= 0) expire();
    else expiry_->start(static_cast<int>(qMin(remaining, static_cast<qint64>(INT_MAX))));
}

void PersonalDataClient::clear()
{
    advanceContext();
    expiry_->stop();
    token_.clear();
    username_.clear();
    userId_.clear();
}

void PersonalDataClient::expire()
{
    if (!loggedIn()) return;
    clear();
    emit credentialsExpired();
}

void PersonalDataClient::login(const QString &username, const QString &password, Callback callback)
{
    authenticate(QStringLiteral("/api/auth/login"), 200, username, password, callback);
}

void PersonalDataClient::registerAccount(const QString &username, const QString &password, Callback callback)
{
    authenticate(QStringLiteral("/api/auth/register"), 201, username, password, callback);
}

void PersonalDataClient::authenticate(const QString &path, int successStatus, const QString &username,
                                      const QString &password, Callback callback)
{
    clear();
    send("POST", path,
         {{QStringLiteral("username"), username}, {QStringLiteral("password"), password}}, false,
         [this, callback, successStatus](int status, const QJsonObject &data, const QString &error) {
        if (status == successStatus) {
            const QByteArray token = data.value(QStringLiteral("token")).toString().toUtf8();
            const QJsonObject user = data.value(QStringLiteral("user")).toObject();
            const QString name = user.value(QStringLiteral("username")).toString();
            const QString userId = user.value(QStringLiteral("id")).toString();
            const QDateTime expires = QDateTime::fromString(data.value(QStringLiteral("expiresAt")).toString(), Qt::ISODateWithMs);
            const qint64 remaining = QDateTime::currentDateTimeUtc().msecsTo(expires);
            if (token.isEmpty() || name.isEmpty() || userId.isEmpty() || !expires.isValid() || remaining <= 0) {
                callback(0, {}, QStringLiteral("认证响应无效"));
                return;
            }
            token_ = token;
            username_ = name;
            userId_ = userId;
            expiresAt_ = expires;
            scheduleExpiry();
        }
        callback(status, {}, error);
    });
}

void PersonalDataClient::request(const QByteArray &method, const QString &path, const QJsonObject &body,
                                 Callback callback)
{
    if (!loggedIn()) {
        callback(401, {}, QStringLiteral("请先登录"));
        return;
    }
    send(method, path, body, true, callback);
}

void PersonalDataClient::validateSurface(const QJsonObject &surface, Callback callback)
{
    send("POST", QStringLiteral("/surface/import"), surface, false, callback);
}

void PersonalDataClient::send(const QByteArray &method, const QString &path, const QJsonObject &body,
                              bool authenticated, Callback callback)
{
    QString configurationError;
    if (!config_.validate(&configurationError)) {
        callback(0, {}, configurationError);
        return;
    }
    QUrl relative(path);
    QUrl url(config_.baseUrl);
    url.setPath(relative.path());
    url.setQuery(relative.query(QUrl::FullyEncoded), QUrl::StrictMode);
    url.setFragment(QString());
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray digest = QCoreApplication::instance()->property("a2ui.catalogDigest").toByteArray();
    if (!digest.isEmpty()) request.setRawHeader("X-A2UI-Catalog-Sha256", digest);
    if (authenticated) request.setRawHeader("Authorization", "Bearer " + token_);
    QNetworkReply *reply = method == "GET" ? network_->get(request)
        : method == "DELETE" ? network_->deleteResource(request)
        : network_->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    pending_.insert(reply);
    const quint64 context = context_;
    QTimer *timeout = new QTimer(reply);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, timeout, context, authenticated, callback]() {
        pending_.remove(reply);
        timeout->stop();
        reply->deleteLater();
        if (context != context_) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonDocument document = QJsonDocument::fromJson(reply->isOpen() ? reply->readAll() : QByteArray());
        if (authenticated && status == 401) {
            expire();
            return;
        }
        if (status >= 200 && status < 300 && (status == 204 || document.isObject())
                && reply->error() == QNetworkReply::NoError) {
            callback(status, document.object(), QString());
            return;
        }
        const QString message = document.object().value(QStringLiteral("error")).toObject()
            .value(QStringLiteral("message")).toString(QStringLiteral("个人数据请求失败，请重试"));
        callback(status >= 400 ? status : 0, {}, message);
    });
    timeout->start(qMin(config_.timeoutMilliseconds, 15000));
}

}
