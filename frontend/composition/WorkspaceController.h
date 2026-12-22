#pragma once
#include "SurfaceRenderer.h"

namespace a2ui {

class WorkspaceController
{
public:
    struct Request {
        quint64 identity;
        quint64 revision;
    };

    explicit WorkspaceController(SurfaceRenderer *renderer) : renderer_(renderer) {}
    Request beginRequest();
    SurfaceApplyResult apply(const QByteArray &surface, const QString &source);
    SurfaceApplyResult submit(const QByteArray &surface, const QString &source, Request request);
    bool isCurrent(Request request) const;
    QByteArray currentSurface() const { return surface_; }
    QString source() const { return source_; }
    quint64 revision() const { return revision_; }
    const SurfaceApplyResult &lastResult() const { return lastResult_; }

private:
    SurfaceRenderer *renderer_;
    QByteArray surface_;
    QString source_;
    quint64 revision_ = 0;
    quint64 requestIdentity_ = 0;
    SurfaceApplyResult lastResult_;
};
}
