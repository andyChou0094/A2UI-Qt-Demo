add_library(a2ui_feature_monitoring STATIC
    MonitoringService.cpp MonitoringService.h
    MonitoringRegistration.cpp MonitoringRegistration.h
)
target_include_directories(a2ui_feature_monitoring PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "../common")
target_link_libraries(a2ui_feature_monitoring PUBLIC a2ui_component_registry Qt5::Network)
