#ifndef A2UI_COMPOSITION_CLIENT_H
#define A2UI_COMPOSITION_CLIENT_H

#include <QByteArray>
#include <QPointer>
#include "WorkspaceController.h"
#include <memory>
#include <QObject>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace a2ui {

class SurfaceRenderer;

class CompositionClientConfig
{
public:
    CompositionClientConfig();
    CompositionClientConfig(const QUrl &baseUrl, int timeoutMilliseconds);

    static CompositionClientConfig fromApplication();
    bool validate(QString *errorMessage = 0) const;

    QUrl baseUrl;
    int timeoutMilliseconds;
};

class CompositionClient : public QObject
{
    Q_OBJECT
public:
    CompositionClient(const CompositionClientConfig &config,
                      SurfaceRenderer *renderer,
                      QObject *parent = 0);

    CompositionClient(const CompositionClientConfig &config, WorkspaceController &workspace, QObject *parent = 0);
    bool isConfigured() const;
    QString configurationError() const;
    bool compose(const QString &prompt, const QByteArray &currentSurfaceJson);
    bool cancel();
    bool isComposing() const;

    void reportCandidateResult(const QByteArray &surface, const QString &notice,
                               const SurfaceApplyResult &result, qint64 elapsed);

signals:
    void compositionCandidate(const QByteArray &surface, const QString &notice,
                              quint64 identity, quint64 revision);
    void compositionApplied(const QByteArray &surfaceJson);
    void surfaceApplyFinished(bool applied, qint64 elapsedMilliseconds);
    void compositionNotice(const QString &code);
    void compositionFailed(const QString &code, const QString &message);
    void compositionCancelled();

private:
    QUrl endpoint() const;
    void handleFinished(QNetworkReply *reply);
    void fail(const QString &code, const QString &message);

    CompositionClientConfig config_;
    std::unique_ptr<WorkspaceController> ownedWorkspace_;
    WorkspaceController *workspace_;
    QNetworkAccessManager *network_;
    QPointer<QNetworkReply> pendingReply_;
    QString requestToken_;
    QString configurationError_;
    bool composing_ = false;
};

} // namespace a2ui

#endif
