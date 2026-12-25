#pragma once

#include "ComponentCatalog.h"
#include "PersonalDataClient.h"
#include <QJsonArray>
#include <QWidget>
#include <memory>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace a2ui {

class HostShell;

class WorkspaceWindow : public QWidget
{
    Q_OBJECT
public:
    explicit WorkspaceWindow(const ComponentCatalog &catalog, QWidget *parent = nullptr);
    ~WorkspaceWindow();
    bool initialize();
    HostShell *host() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct Workbench;
    using Action = std::function<void()>;

    void buildControls();
    bool replaceWorkspace(const QByteArray &surface, const QString &session, const QString &title);
    void setBusy(bool busy);
    void updateControls();
    void report(const QString &message);
    void authenticate(bool registering);
    void logout(bool closing);
    void resetGuest(const QString &message);
    void refreshSessions();
    void browseSession(const QString &session, const QString &title);
    void selectSession();
    void continueSession(const QString &session);
    void removeSession();
    void newSession();
    void leave(Action action);
    void ensureSession(Action action);
    void compose(const QString &prompt);
    void saveManual();
    void saveTurn(const QString &input, const QString &source);
    void sendPendingSave();
    void abandonSave();
    bool dirty() const;
    QString selectedSession() const;
    QString sessionPath(const QString &session) const;
    void previewTurn();
    void previewFavorite();
    void closePreview();
    void renderPreview(const QByteArray &surface);
    void showPreview(const QString &title, const QString &source, bool favorite);
    void setPreviewSource(const QString &source);
    void elidePreviewSource();
    void showPreviewError(const QString &message);
    void refreshFavorites();
    void favoriteCurrent();
    void deleteFavorite();
    void showPreviewPane();

    ComponentCatalog catalog_;
    PersonalDataClient client_;
    std::unique_ptr<Workbench> workbench_;
    QVBoxLayout *layout_;
    QWidget *panel_ = nullptr;
    QWidget *personal_ = nullptr;
    QPushButton *login_ = nullptr;
    QPushButton *register_ = nullptr;
    QPushButton *logout_ = nullptr;
    QPushButton *new_ = nullptr;
    QPushButton *continue_ = nullptr;
    QPushButton *remove_ = nullptr;
    QPushButton *browse_ = nullptr;
    QPushButton *save_ = nullptr;
    QPushButton *favoriteSave_ = nullptr;
    QPushButton *deleteFavorite_ = nullptr;
    QLineEdit *favoriteName_ = nullptr;
    QLineEdit *favoriteQuery_ = nullptr;
    QListWidget *favoriteList_ = nullptr;
    QLabel *favoriteTitle_ = nullptr;
    QPushButton *retry_ = nullptr;
    QPushButton *abandon_ = nullptr;
    QLabel *identity_ = nullptr;
    QLabel *state_ = nullptr;
    QLabel *feedback_ = nullptr;
    QLabel *historyTitle_ = nullptr;
    QLineEdit *query_ = nullptr;
    QListWidget *sessions_ = nullptr;
    QListWidget *turns_ = nullptr;
    QWidget *preview_ = nullptr;
    QScrollArea *previewScroll_ = nullptr;
    QLabel *previewTitle_ = nullptr;
    QLabel *previewSource_ = nullptr;
    QPushButton *closePreview_ = nullptr;
    QPushButton *applyPreview_ = nullptr;
    QByteArray previewSurface_;
    QByteArray defaultSurface_;
    QString previewSourceFull_;
    QString previewFavoriteId_;
    QString sessionId_;
    QString sessionTitle_;
    QString browseId_;
    QString browseTitle_;
    QString createId_;
    QJsonObject baseline_;
    QJsonObject pendingSave_;
    Action afterSave_;
    quint64 workspaceGeneration_ = 0;
    quint64 listRequest_ = 0;
    quint64 browseRequest_ = 0;
    quint64 previewRequest_ = 0;
    quint64 favoriteListRequest_ = 0;
    bool busy_ = false;
    bool previewApplying_ = false;
    bool previewFavorite_ = false;
    bool abandonedSave_ = false;
    bool logoutClosing_ = false;
    bool allowClose_ = false;
};

}
