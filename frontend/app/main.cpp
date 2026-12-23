#include "CalculationRegistration.h"
#include "ComponentCatalog.h"
#include "MonitoringRegistration.h"
#include "MonitoringService.h"
#include "CompositionClient.h"
#include <memory>
#include "LocalToolsRegistration.h"
#include "CalculationService.h"
#include "HostShell.h"
#include "Theme.h"
#include "WidgetRegistry.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QUrl>

namespace {

void applyLoopbackConfiguration(QApplication *application)
{
    const QByteArray calculationUrl = qgetenv("A2UI_CALCULATION_API_BASE_URL");
    const QByteArray compositionUrl = qgetenv("A2UI_COMPOSITION_API_BASE_URL");
    const QByteArray compositionTimeout = qgetenv("A2UI_COMPOSITION_TIMEOUT_MS");
    if (!calculationUrl.isEmpty()) {
        application->setProperty("a2ui.calculationApiBaseUrl",
                                 QUrl(QString::fromLocal8Bit(calculationUrl)));
    }
    if (!compositionUrl.isEmpty()) {
        application->setProperty("a2ui.compositionApiBaseUrl",
                                 QUrl(QString::fromLocal8Bit(compositionUrl)));
    }
    if (!compositionTimeout.isEmpty()) {
        bool valid = false;
        const int timeout = QString::fromLatin1(compositionTimeout).toInt(&valid);
        if (valid && timeout > 0) {
            application->setProperty("a2ui.compositionApiTimeoutMs", timeout);
        } else {
            qWarning("Ignoring invalid A2UI_COMPOSITION_TIMEOUT_MS");
        }
    }
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    applyLoopbackConfiguration(&application);
    const a2ui::ThemeResult theme = a2ui::applyHostTheme(&application);
    if (!theme.loaded) {
        qWarning("%s", qPrintable(theme.diagnostic));
    }

    a2ui::ComponentCatalog catalog;
    QString error;
    if (!a2ui::ComponentCatalog::load(&catalog, &error)) {
        qCritical("%s", qPrintable(error));
        return 1;
    }
    application.setProperty("a2ui.catalogDigest", catalog.digest);
    application.setProperty("a2ui.defaultPreset", catalog.defaultPreset);
    a2ui::WidgetRegistry registry;
    std::unique_ptr<a2ui::CalculationService> calculationService;
    std::unique_ptr<a2ui::MonitoringService> monitoringService;
    const QMap<QString, std::function<bool()>> modules = {
        {QStringLiteral("calculation"), [&]() {
            calculationService.reset(new a2ui::CalculationService(a2ui::CalculationServiceConfig::fromApplication()));
            return a2ui::registerCalculationWidgets(registry, calculationService.get(), &error);
        }},
        {QStringLiteral("local_tools"), [&]() {
            return a2ui::registerLocalToolWidgets(registry, &error);
        }},
        {QStringLiteral("monitoring"), [&]() {
            monitoringService.reset(new a2ui::MonitoringService(a2ui::CompositionClientConfig::fromApplication().baseUrl));
            return a2ui::registerMonitoringWidgets(registry, monitoringService.get(), &error);
        }}
    };
    for (const QString &module : catalog.modules) {
        const auto registration = modules.constFind(module);
        if (registration == modules.constEnd()) {
            qCritical("Unknown enabled module: %s", qPrintable(module));
            return 1;
        }
        if (!registration.value()()) {
            qCritical("%s", qPrintable(error));
            return 1;
        }
    }
    if (!catalog.matches(registry, &error)) {
        qCritical("%s", qPrintable(error));
        return 1;
    }
    a2ui::HostShell dynamicWindow(registry, a2ui::SurfaceValidator(catalog.multiplicity), catalog);
    if (!dynamicWindow.restoreDefaultSurface()) {
        QMessageBox::critical(0, QStringLiteral("初始化失败"),
                              QStringLiteral("初始动态 Surface 无法应用"));
        return 1;
    }
    bool widthOk = false, heightOk = false;
    const int width = qEnvironmentVariableIntValue("A2UI_DEMO_SCREENSHOT_WIDTH", &widthOk);
    const int height = qEnvironmentVariableIntValue("A2UI_DEMO_SCREENSHOT_HEIGHT", &heightOk);
    dynamicWindow.resize(widthOk && width > 0 ? width : 900, heightOk && height > 0 ? height : 700);
    dynamicWindow.show();
    if (qEnvironmentVariableIsSet("A2UI_DEMO_OPEN_MARKET")
            && dynamicWindow.marketToggleButton()) {
        dynamicWindow.marketToggleButton()->click();
    }
    if (qEnvironmentVariableIsSet("A2UI_DEMO_OPEN_LAYOUT_EDIT")) {
        dynamicWindow.setLayoutEditing(true);
    }

    const QByteArray screenshotDirectory = qgetenv("A2UI_DEMO_SCREENSHOT_DIR");
    if (!screenshotDirectory.isEmpty()) {
        const QByteArray screenshotSurfacePath = qgetenv("A2UI_DEMO_SCREENSHOT_SURFACE_PATH");
        if (!screenshotSurfacePath.isEmpty()) {
            QFile surfaceFile(QString::fromLocal8Bit(screenshotSurfacePath));
            if (!surfaceFile.open(QIODevice::ReadOnly)
                    || !dynamicWindow.applySurface(surfaceFile.readAll()).applied) {
                qWarning("Representative screenshot SurfaceSpec could not be applied");
                return 2;
            }
        }
        QTimer::singleShot(2500, &application, [&application,
                                                &dynamicWindow,
                                                screenshotDirectory]() {
            QDir directory;
            const QString path = QString::fromLocal8Bit(screenshotDirectory);
            const bool directoryReady = directory.mkpath(path);
            QDir output(path);
            const bool dynamicSaved = dynamicWindow.grab().save(
                output.filePath(QStringLiteral("dynamic-host.png")));
            application.exit(directoryReady && dynamicSaved ? 0 : 2);
        });
    }
    return application.exec();
}
