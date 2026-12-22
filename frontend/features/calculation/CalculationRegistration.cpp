#include "CalculationRegistration.h"
#include "CalculationWidgets.h"
#include "WidgetRegistry.h"
namespace a2ui {
bool registerCalculationWidgets(WidgetRegistry &registry, CalculationService *service, QString *errorMessage)
{
    if (!registry.registerFactory(
            QStringLiteral("Calculator"),
            [service](QWidget *parent) { return new Calculator(service, parent); },
            errorMessage)) {
        return false;
    }
    if (!registry.registerFactory(
            QStringLiteral("CalculationHistory"),
            [service](QWidget *parent) { return new CalculationHistory(service, parent); },
            errorMessage)) {
        return false;
    }
    if (!registry.registerFactory(
            QStringLiteral("CalculationStats"),
            [service](QWidget *parent) { return new CalculationStats(service, parent); },
            errorMessage)) {
        return false;
    }
    return true;
}
}
