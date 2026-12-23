#include "SurfaceCompileClient.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QVariant>

namespace a2ui {

SurfaceCompileClient::SurfaceCompileClient(const CompositionClientConfig &config,
                                           QObject *parent)
    : QObject(parent), config_(config), network_(new QNetworkAccessManager(this))
{
    config_.validate(&configurationError_);
}

bool SurfaceCompileClient::isConfigured() const
{
    return configurationError_.isEmpty();
}

QString SurfaceCompileClient::configurationError() const
{
    return configurationError_;
}

bool SurfaceCompileClient::compile(const QByteArray &currentSurfaceJson,
                                   const QJsonObject &plan,
                                   WorkspaceController::Request token)
{
    if (!isConfigured()) {
        fail(QStringLiteral("configuration_error"), configurationError_);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument current = QJsonDocument::fromJson(currentSurfaceJson, &parseError);
    if (parseError.error != QJsonParseError::NoError || !current.isObject()) {
        fail(QStringLiteral("invalid_current_surface"),
             QStringLiteral("Current Surface must be a JSON object"));
        return false;
    }
    QJsonObject body;
    body.insert(QStringLiteral("currentSurface"), current.object());
    body.insert(QStringLiteral("plan"), plan);
    QUrl url(config_.baseUrl);
    url.setPath(QStringLiteral("/surface/compile"));
    url.setQuery(QString());
    url.setFragment(QString());
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray digest = QCoreApplication::instance()->property("a2ui.catalogDigest").toByteArray();
    if (!digest.isEmpty()) {
        request.setRawHeader("X-A2UI-Catalog-Sha256", digest);
    }
    QNetworkReply *reply = network_->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    reply->setProperty("a2uiIdentity", QVariant::fromValue(token.identity));
    reply->setProperty("a2uiRevision", QVariant::fromValue(token.revision));
    reply->setProperty("a2uiTimedOut", false);
    QTimer *timer = new QTimer(reply);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, reply, [reply]() {
        reply->setProperty("a2uiTimedOut", true);
        reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, timer]() {
        timer->stop();
        handleFinished(reply);
        reply->deleteLater();
    });
    timer->start(config_.timeoutMilliseconds);
    return true;
}

void SurfaceCompileClient::handleFinished(QNetworkReply *reply)
{
    if (reply->property("a2uiTimedOut").toBool()) {
        fail(QStringLiteral("timeout"), QStringLiteral("Surface compile request timed out"));
        return;
    }
    const QByteArray bytes = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
        QJsonParseError parseError;
        const QJsonObject response = QJsonDocument::fromJson(bytes, &parseError).object();
        const QJsonObject error = response.value(QStringLiteral("error")).toObject();
        fail(error.value(QStringLiteral("code")).toString(QStringLiteral("compile_failed")),
             error.value(QStringLiteral("message")).toString(reply->errorString()));
        return;
    }
    QJsonParseError parseError;
    const QJsonObject object = QJsonDocument::fromJson(bytes, &parseError).object();
    if (parseError.error != QJsonParseError::NoError
            || object.size() != 1 || !object.value(QStringLiteral("surface")).isObject()) {
        fail(QStringLiteral("invalid_response"),
             QStringLiteral("Surface compile API returned an invalid response"));
        return;
    }
    const QByteArray surface = QJsonDocument(
        object.value(QStringLiteral("surface")).toObject()).toJson(QJsonDocument::Compact);
    emit candidateReady(surface,
                        reply->property("a2uiIdentity").toULongLong(),
                        reply->property("a2uiRevision").toULongLong());
}

void SurfaceCompileClient::fail(const QString &code, const QString &message)
{
    emit compileFailed(code, message);
}

}
