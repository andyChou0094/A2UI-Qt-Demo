#pragma once
#include <QString>
namespace a2ui {
class WidgetRegistry;
class CalculationService;
bool registerLocalToolWidgets(WidgetRegistry &registry, QString *errorMessage);
}
