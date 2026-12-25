#ifndef A2UI_HOST_SHELL_H
#define A2UI_HOST_SHELL_H

#include "ComponentCatalog.h"
#include "LayoutPlanBuilder.h"
#include "SurfaceRenderer.h"
#include "WorkspaceController.h"

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QWidget>
#include <functional>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSplitter;
class QTimer;
class QVBoxLayout;

namespace a2ui {

class SurfaceRenderer;
class ComponentMarketPanel;
class CompositionClient;
class SurfaceDocumentClient;
class SurfaceCompileClient;
class WidgetRegistry;
class LayoutDropOverlay;

class HostShell : public QWidget
{
    Q_OBJECT
public:
    explicit HostShell(const WidgetRegistry &registry, QWidget *parent = 0);
    HostShell(const WidgetRegistry &registry, const SurfaceValidator &validator, QWidget *parent = 0);
    HostShell(const WidgetRegistry &registry, const SurfaceValidator &validator,
              const ComponentCatalog &catalog, QWidget *parent = 0);
    ~HostShell();

    SurfaceApplyResult applySurface(const QByteArray &surfaceJson);

    QLineEdit *promptInput() const;
    QPushButton *composeButton() const;
    QPushButton *cancelComposeButton() const;
    void cancelComposition();
    QLabel *progressLabel() const;
    QLabel *statusSummary() const;
    QPushButton *diagnosticsToggle() const;
    QScrollArea *surfaceScrollArea() const;
    QWidget *surfaceHost() const;
    QPlainTextEdit *statusPanel() const;
    QPushButton *importButton() const;
    QPushButton *exportButton() const;
    QPushButton *restoreDefaultButton() const;
    QSplitter *workspaceSplitter() const;
    QLabel *surfaceMetadata() const;
    QByteArray currentSurfaceJson() const;
    bool importSurfaceDocument(const QByteArray &document);
    bool exportCurrentSurface(const QString &targetPath);
    bool restoreDefaultSurface();

    bool addComponent(const QString &componentType);
    bool applyPreset(const QString &presetId);
    bool removeComponent(const QString &componentId);
    bool applyManualDrop(const ComponentDragSource &source, const LayoutDropTarget &target);
    bool resolveLayoutDrop(const QPointF &positionInSurfaceHost,
                           const ComponentDragSource &source,
                           LayoutDropTarget *target,
                           QString *diagnostic = 0) const;
    void setLayoutEditing(bool enabled);
    bool isLayoutEditing() const;
    QPushButton *marketToggleButton() const;
    QPushButton *layoutEditButton() const;
    ComponentMarketPanel *componentMarketPanel() const;

    bool isDragging() const { return componentDragActive_; }
    bool isBusy() const { return operationPending_ || externalBusy_; }
    void setExternalBusy(bool busy);
    void setPersonalPanel(QWidget *panel);
    void setCompositionGate(const std::function<void(const QString &)> &gate) { compositionGate_ = gate; }
    void composePrompt(const QString &prompt);
    bool applyHistory(const QByteArray &surface);
    bool applyFavorite(const QByteArray &surface);
    SurfaceApplyResult restoreSessionSurface(const QByteArray &surface);

signals:
    void layoutChanged();
    void operationChanged();
    void compositionCommitted(const QString &prompt);

private:
    void setupMarketPanel();
    void setupLayoutEditing();
    void syncOperationControls();
    void onSurfaceChanged();
    void refreshLayoutDecorations();
    void positionLayoutDecorations();
    void clearLayoutDecorations();
    void setLayoutHandlesEnabled(bool enabled);
    bool startComponentDrag(const ComponentDragSource &source, QWidget *sourceWidget);
    bool startCompileRequest(const QByteArray &surface, quint64 baselineRevision,
                             const QJsonObject &plan, const QString &source,
                             const QString &successText);
    bool applyManualDropFromSurface(const QByteArray &surface, quint64 baselineRevision,
                                    const ComponentDragSource &source,
                                    const LayoutDropTarget &target);
    bool requestDocumentImport(const QByteArray &document, const QString &source,
                               const QString &successText, const QString &busyText);
    QMap<QString, QRectF> currentNodeRects() const;
    int typeCount(const QString &type) const;
    void setConsoleState(const QString &kind, const QString &text);
    void updateDiagnosticTitle();
    void appendDiagnostic(const QString &summary, const QString &code,
                          const QString &rawDiagnostic, bool updateSummary = true,
                          const QString &operation = QString());
    SurfaceApplyResult applySurfaceWithSource(const QByteArray &surfaceJson,
                                              const QString &source,
                                              const QString &successText);
    void updateSurfaceMetadata(const QByteArray &surfaceJson,
                               const QString &source,
                               const QString &state);
    void setDocumentButtonsEnabled(bool enabled);

    QLabel *statusSummary_;
    QPushButton *diagnosticsToggle_;
    QLineEdit *promptInput_;
    QPushButton *composeButton_;
    QPushButton *cancelComposeButton_;
    QPushButton *importButton_;
    QPushButton *exportButton_;
    QPushButton *restoreDefaultButton_;
    QLabel *progressLabel_;
    QLabel *surfaceMetadata_;
    QSplitter *workspaceSplitter_;
    QScrollArea *surfaceScrollArea_;
    QWidget *surfaceHost_;
    QPlainTextEdit *statusPanel_;
    SurfaceRenderer *renderer_;
    CompositionClient *compositionClient_;
    SurfaceDocumentClient *surfaceDocumentClient_;
    SurfaceCompileClient *compileClient_;
    WorkspaceController *workspace_;
    SurfaceValidator validator_;
    ComponentCatalog catalog_;
    ComponentMarketPanel *marketPanel_;
    QPushButton *marketToggle_;
    QPushButton *layoutEditButton_;
    LayoutDropOverlay *dropOverlay_;
    QTimer *layoutDecorationTimer_;
    QMap<QString, QWidget *> layoutHandles_;
    QString pendingExportPath_;
    QString pendingDocumentSource_;
    QString pendingDocumentSuccess_;
    QString pendingCompileSource_;
    QString pendingCompileSuccess_;
    QString marketStatusMessage_;
    QByteArray dragBaselineSurface_;
    quint64 dragBaselineRevision_ = 0;
    quint64 documentRevision_ = 0;
    bool operationPending_ = false;
    bool externalBusy_ = false;
    std::function<void(const QString &)> compositionGate_;
    QString pendingPrompt_;
    QVBoxLayout *personalSlot_ = nullptr;
    int diagnosticNumber_ = 0;
    bool layoutEditing_ = false;
    bool componentDragActive_ = false;
};

} // namespace a2ui

#endif
