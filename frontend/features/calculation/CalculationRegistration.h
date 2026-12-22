#pragma once
#include <QString>
namespace a2ui {
class WidgetRegistry;
class CalculationService;
bool registerCalculationWidgets(WidgetRegistry &registry, CalculationService *service, QString *errorMessage);
}
