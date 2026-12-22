#include "LocalToolsRegistration.h"
#include "LocalToolWidgets.h"
#include "WidgetRegistry.h"
namespace a2ui {
bool registerLocalToolWidgets(WidgetRegistry &registry, QString *errorMessage)
{
    if (!registry.registerFactory(
            QStringLiteral("Clock"),
            [](QWidget *parent) { return new Clock(parent); },
            errorMessage)) {
        return false;
    }
    return registry.registerFactory(
        QStringLiteral("NotePad"),
        [](QWidget *parent) { return new NotePad(parent); },
        errorMessage);
}
}
