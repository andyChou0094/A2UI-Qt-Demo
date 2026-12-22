#include <QCoreApplication>
#include "SurfaceDocumentClient.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QVariant>

namespace a2ui {

SurfaceDocumentClient::SurfaceDocumentClient(const CompositionClientConfig &config,
                                             QObject *parent)
    : QObject(parent), config_(config), network_(new QNetworkAccessManager(this))
{
    config_.validate(&configurationError_);
}

bool SurfaceDocumentClient::isConfigured() const { return configurationError_.isEmpty(); }
QString SurfaceDocumentClient::configurationError() const { return configurationError_; }

bool SurfaceDocumentClient::importDocument(const QByteArray &document, WorkspaceController::Request token)
{
    return send(QStringLiteral("import"), QStringLiteral("/surface/import"), document, false, token);
}

bool SurfaceDocumentClient::exportDocument(const QByteArray &document)
{
    return send(QStringLiteral("export"), QStringLiteral("/surface/export"), document, false);
}

bool SurfaceDocumentClient::requestDefault(WorkspaceController::Request token)
{
    return send(QStringLiteral("default"), QStringLiteral("/surface/default"), QByteArray(), true, token);
}

bool SurfaceDocumentClient::send(const QString &operation, const QString &path,
                                 const QByteArray &body, bool useGet, WorkspaceController::Request token)
{
    if (!isConfigured()) {
        fail(operation, QStringLiteral("configuration_error"), configurationError_);
        return false;
    }
    QUrl url(config_.baseUrl);
    url.setPath(path);
    url.setQuery(QString());
    url.setFragment(QString());
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    const QByteArray digest = QCoreApplication::instance()->property("a2ui.catalogDigest").toByteArray();
    if (!digest.isEmpty()) request.setRawHeader("X-A2UI-Catalog-Sha256", digest);
    QNetworkReply *reply = useGet ? network_->get(request) : network_->post(request, body);
    reply->setProperty("a2uiIdentity", QVariant::fromValue(token.identity));
    reply->setProperty("a2uiRevision", QVariant::fromValue(token.revision));
    reply->setProperty("a2uiOperation", operation);
    if (operation == QStringLiteral("export")) reply->setProperty("requestedDocument", body);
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

void SurfaceDocumentClient::handleFinished(QNetworkReply *reply)
{
    const QString operation = reply->property("a2uiOperation").toString();
    if (reply->property("a2uiTimedOut").toBool()) {
        fail(operation, QStringLiteral("timeout"), QStringLiteral("Surface document request timed out"));
        return;
    }
    const QByteArray bytes = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
        QJsonParseError parseError;
        const QJsonObject response = QJsonDocument::fromJson(bytes, &parseError).object();
        const QJsonObject error = response.value(QStringLiteral("error")).toObject();
        fail(operation,
             error.value(QStringLiteral("code")).toString(QStringLiteral("surface_document_failed")),
             error.value(QStringLiteral("message")).toString(reply->errorString()));
        return;
    }
    if (operation == QStringLiteral("export")) {
        QJsonParseError error;
        const QJsonDocument actual = QJsonDocument::fromJson(bytes, &error);
        const QJsonDocument expected = QJsonDocument::fromJson(reply->property("requestedDocument").toByteArray());
        if (bytes.size() > 64 * 1024 || error.error != QJsonParseError::NoError
            || !actual.isObject() || actual != expected) {
            fail(operation, QStringLiteral("invalid_response"), QStringLiteral("Export does not match current Surface"));
            return;
        }
        QString fileName = QStringLiteral("surface-main.json");
        const QString disposition = QString::fromLatin1(reply->rawHeader("Content-Disposition"));
        const QRegularExpression expression(QStringLiteral("filename=\\\"?([^\\\";]+)"));
        const QRegularExpressionMatch match = expression.match(disposition);
        if (match.hasMatch()) {
            fileName = match.captured(1);
        }
        emit exportReady(bytes, fileName);
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument response = QJsonDocument::fromJson(bytes, &parseError);
    const QJsonObject object = response.object();
    if (parseError.error != QJsonParseError::NoError || !response.isObject()
            || object.size() != 1 || !object.value(QStringLiteral("surface")).isObject()) {
        fail(operation, QStringLiteral("invalid_response"),
             QStringLiteral("Surface document API returned an invalid response"));
        return;
    }
    const QByteArray surface = QJsonDocument(
        object.value(QStringLiteral("surface")).toObject()).toJson(QJsonDocument::Compact);
    emit candidateReady(operation, surface, reply->property("a2uiIdentity").toULongLong(),
                        reply->property("a2uiRevision").toULongLong());
    if (operation == QStringLiteral("import")) {
        emit importValidated(surface);
    } else {
        emit defaultReady(surface);
    }
}

void SurfaceDocumentClient::fail(const QString &operation, const QString &code,
                                 const QString &message)
{
    emit documentFailed(operation, code, message);
}

} // namespace a2ui
