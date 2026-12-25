#include "CompositionClient.h"

#include "SurfaceRenderer.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUuid>
#include <QVariant>

namespace {

void setError(QString *errorMessage, const QString &message)
{
    if (errorMessage) {
        *errorMessage = message;
    }
}

bool isLoopbackHost(const QString &host)
{
    if (host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    const QHostAddress address(host);
    return !address.isNull() && address.isLoopback();
}

} // namespace

namespace a2ui {

CompositionClientConfig::CompositionClientConfig()
    : baseUrl(QStringLiteral("http://127.0.0.1:8000")),
      timeoutMilliseconds(120000)
{
}

CompositionClientConfig::CompositionClientConfig(const QUrl &url, int timeout)
    : baseUrl(url), timeoutMilliseconds(timeout)
{
}

CompositionClientConfig CompositionClientConfig::fromApplication()
{
    CompositionClientConfig config;
    QCoreApplication *application = QCoreApplication::instance();
    if (!application) {
        return config;
    }
    const QVariant url = application->property("a2ui.compositionApiBaseUrl");
    const QVariant timeout = application->property("a2ui.compositionApiTimeoutMs");
    if (url.isValid()) {
        config.baseUrl = QUrl(url.toString());
    }
    if (timeout.isValid()) {
        config.timeoutMilliseconds = timeout.toInt();
    }
    return config;
}

bool CompositionClientConfig::validate(QString *errorMessage) const
{
    if (!baseUrl.isValid() || baseUrl.scheme() != QStringLiteral("http")
            || !isLoopbackHost(baseUrl.host())) {
        setError(errorMessage,
                 QStringLiteral("Composition API must use HTTP on a local loopback host"));
        return false;
    }
    if (!baseUrl.userInfo().isEmpty() || !baseUrl.query().isEmpty()
            || !baseUrl.fragment().isEmpty()) {
        setError(errorMessage,
                 QStringLiteral("Composition API base URL must not contain credentials, query, or fragment"));
        return false;
    }
    if (timeoutMilliseconds <= 0) {
        setError(errorMessage, QStringLiteral("Composition API timeout must be positive"));
        return false;
    }
    return true;
}

CompositionClient::CompositionClient(const CompositionClientConfig &config,
                                     SurfaceRenderer *renderer,
                                     QObject *parent)
    : QObject(parent),
      config_(config),
      ownedWorkspace_(renderer ? new WorkspaceController(renderer) : nullptr),
      workspace_(ownedWorkspace_.get()),
      network_(new QNetworkAccessManager(this))
{
    config_.validate(&configurationError_);
    if (!workspace_ && configurationError_.isEmpty()) {
        configurationError_ = QStringLiteral("Composition renderer is unavailable");
    }
    connect(this, &CompositionClient::compositionCandidate, this,
            [this](const QByteArray &surface, const QString &notice, quint64 identity, quint64 revision) {
        QElapsedTimer timer;
        timer.start();
        const auto result = workspace_->submit(surface, QStringLiteral("模型"), {identity, revision});
        reportCandidateResult(surface, notice, result, timer.elapsed());
    });
}

CompositionClient::CompositionClient(const CompositionClientConfig &config,
                                     WorkspaceController &workspace,
                                     QObject *parent)
    : QObject(parent), config_(config), workspace_(&workspace),
      network_(new QNetworkAccessManager(this))
{
    config_.validate(&configurationError_);
}

bool CompositionClient::isConfigured() const
{
    return configurationError_.isEmpty();
}

QString CompositionClient::configurationError() const
{
    return configurationError_;
}

bool CompositionClient::compose(const QString &prompt, const QByteArray &currentSurfaceJson)
{
    if (!isConfigured()) {
        fail(QStringLiteral("configuration_error"), configurationError_);
        return false;
    }
    if (composing_) {
        fail(QStringLiteral("composition_in_progress"),
             QStringLiteral("Another composition request is still running"));
        return false;
    }
    if (prompt.trimmed().isEmpty()) {
        fail(QStringLiteral("invalid_request"), QStringLiteral("Prompt must not be empty"));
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
    body.insert(QStringLiteral("prompt"), prompt);
    body.insert(QStringLiteral("currentSurface"), current.object());
    requestToken_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QNetworkRequest request(endpoint());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("X-A2UI-Composition-Token", requestToken_.toUtf8());
    const QByteArray digest = QCoreApplication::instance()->property("a2ui.catalogDigest").toByteArray();
    if (!digest.isEmpty()) request.setRawHeader("X-A2UI-Catalog-Sha256", digest);
    QNetworkReply *reply = network_->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    pendingReply_ = reply;
    composing_ = true;
    const WorkspaceController::Request token = workspace_->beginRequest();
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
        const bool current = pendingReply_ == reply;
        if (current) {
            pendingReply_.clear();
            requestToken_.clear();
            composing_ = false;
        }
        if (current && !reply->property("a2uiCancelled").toBool()) handleFinished(reply);
        reply->deleteLater();
    });
    timer->start(config_.timeoutMilliseconds);
    return true;
}

bool CompositionClient::cancel()
{
    if (!composing_ || !pendingReply_) return false;
    QNetworkReply *reply = pendingReply_;
    const QString token = requestToken_;
    pendingReply_.clear();
    requestToken_.clear();
    composing_ = false;
    if (!token.isEmpty()) {
        QUrl url(config_.baseUrl);
        url.setPath(QStringLiteral("/compose/%1/cancel").arg(token));
        url.setQuery(QString());
        url.setFragment(QString());
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        QNetworkReply *cancelReply = network_->post(request, QByteArray());
        connect(cancelReply, &QNetworkReply::finished, cancelReply, &QObject::deleteLater);
    }
    reply->setProperty("a2uiCancelled", true);
    reply->abort();
    emit compositionCancelled();
    return true;
}

bool CompositionClient::isComposing() const
{
    return composing_;
}

QUrl CompositionClient::endpoint() const
{
    QUrl url(config_.baseUrl);
    url.setPath(QStringLiteral("/compose"));
    url.setQuery(QString());
    url.setFragment(QString());
    return url;
}

void CompositionClient::handleFinished(QNetworkReply *reply)
{
    const WorkspaceController::Request token = {reply->property("a2uiIdentity").toULongLong(),
        reply->property("a2uiRevision").toULongLong()};
    if (!workspace_->isCurrent(token)) {
        fail(QStringLiteral("stale_layout"), QStringLiteral("布局请求已过期"));
        return;
    }
    if (reply->property("a2uiTimedOut").toBool()) {
        fail(QStringLiteral("timeout"), QStringLiteral("Composition request timed out"));
        return;
    }
    const QByteArray responseBytes = reply->readAll();
    QJsonParseError parseError;
    const QJsonDocument response = QJsonDocument::fromJson(responseBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !response.isObject()) {
        fail(QStringLiteral("invalid_response"),
             QStringLiteral("Composition API returned invalid JSON"));
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject object = response.object();
    if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
        const QJsonObject error = object.value(QStringLiteral("error")).toObject();
        const QString code = error.value(QStringLiteral("code")).toString(
            QStringLiteral("composition_failed"));
        const QString message = error.value(QStringLiteral("message")).toString(
            reply->errorString());
        fail(code, message);
        return;
    }
    QString noticeCode;
    if (object.contains(QStringLiteral("notice"))) {
        const QJsonObject notice = object.value(QStringLiteral("notice")).toObject();
        noticeCode = notice.value(QStringLiteral("code")).toString();
        if (notice.size() != 1 || (noticeCode != QStringLiteral("ambiguous_layout")
                && noticeCode != QStringLiteral("ambiguous_layout_fallback"))) {
            fail(QStringLiteral("invalid_response"), QStringLiteral("Invalid composition notice"));
            return;
        }
    }
    if (object.size() != (noticeCode.isEmpty() ? 1 : 2)
            || !object.value(QStringLiteral("surface")).isObject()) {
        fail(QStringLiteral("invalid_response"),
             QStringLiteral("Composition response must contain only a complete surface"));
        return;
    }
    const QByteArray surface = QJsonDocument(
        object.value(QStringLiteral("surface")).toObject()).toJson(QJsonDocument::Compact);
    emit compositionCandidate(surface, noticeCode, token.identity, token.revision);
}

void CompositionClient::reportCandidateResult(const QByteArray &surface, const QString &noticeCode,
                                              const SurfaceApplyResult &result, qint64 elapsed)
{
    emit surfaceApplyFinished(result.applied, elapsed);
    if (!result.applied) {
        fail(QStringLiteral("invalid_surface"), result.diagnostics.join(QStringLiteral("; ")));
        return;
    }
    emit compositionApplied(surface);
    if (!noticeCode.isEmpty()) {
        emit compositionNotice(noticeCode);
    }
}

void CompositionClient::fail(const QString &code, const QString &message)
{
    emit compositionFailed(code, message);
}

} // namespace a2ui
