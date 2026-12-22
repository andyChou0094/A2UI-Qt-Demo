#pragma once
#include "CalculationRegistration.h"
#include "LocalToolsRegistration.h"
namespace a2ui {
inline bool registerDemoWidgetFactories(WidgetRegistry &registry, QString *error = nullptr) {
    return registerCalculationWidgets(registry, nullptr, error) && registerLocalToolWidgets(registry, error);
}
}
