#include "WorkspaceController.h"
#include <QJsonDocument>
#include <QCoreApplication>
#include <QThread>

namespace {

bool guiThread()
{
    const auto application = QCoreApplication::instance();
    return application && QThread::currentThread() == application->thread();
}

}

namespace a2ui {

WorkspaceController::Request WorkspaceController::beginRequest()
{
    if (!guiThread()) return {0, 0};
    return {++requestIdentity_, revision_};
}


bool WorkspaceController::isCurrent(Request request) const
{
    return guiThread() && request.identity != 0 && request.identity == requestIdentity_ && request.revision == revision_;
}

SurfaceApplyResult WorkspaceController::submit(const QByteArray &surface, const QString &source,
                                               Request request)
{
    if (!isCurrent(request)) {
        SurfaceApplyResult result;
        result.diagnostics << QStringLiteral("布局请求已过期");
        return result;
    }
    return apply(surface, source);
}

SurfaceApplyResult WorkspaceController::apply(const QByteArray &surface, const QString &source)
{
    if (!guiThread() || !renderer_) {
        SurfaceApplyResult result;
        result.diagnostics << QStringLiteral("Workspace requires a valid GUI-thread Renderer");
        return result;
    }
    lastResult_ = renderer_->apply(surface);
    if (lastResult_.applied) {
        surface_ = QJsonDocument::fromJson(surface).toJson(QJsonDocument::Compact);
        source_ = source;
        ++revision_;
    }
    return lastResult_;
}

}
