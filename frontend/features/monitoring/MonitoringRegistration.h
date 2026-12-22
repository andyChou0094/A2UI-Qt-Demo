#pragma once
#include <QString>
namespace a2ui {
class WidgetRegistry;
class MonitoringService;
bool registerMonitoringWidgets(WidgetRegistry &registry, MonitoringService *service, QString *error);
}
