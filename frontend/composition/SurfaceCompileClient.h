#ifndef A2UI_SURFACE_COMPILE_CLIENT_H
#define A2UI_SURFACE_COMPILE_CLIENT_H

#include "CompositionClient.h"

#include <QByteArray>
#include <QJsonObject>
#include <QObject>

class QNetworkAccessManager;
class QNetworkReply;

namespace a2ui {

class SurfaceCompileClient : public QObject
{
    Q_OBJECT
public:
    explicit SurfaceCompileClient(const CompositionClientConfig &config,
                                  QObject *parent = 0);

    bool isConfigured() const;
    QString configurationError() const;
    bool compile(const QByteArray &currentSurfaceJson,
                 const QJsonObject &plan,
                 WorkspaceController::Request token);

signals:
    void candidateReady(const QByteArray &surfaceJson, quint64 identity, quint64 revision);
    void compileFailed(const QString &code, const QString &message);

private:
    void handleFinished(QNetworkReply *reply);
    void fail(const QString &code, const QString &message);

    CompositionClientConfig config_;
    QNetworkAccessManager *network_;
    QString configurationError_;
};

}

#endif
