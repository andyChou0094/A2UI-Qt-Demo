add_library(a2ui_component_registry STATIC WidgetRegistry.cpp WidgetRegistry.h ComponentCatalog.cpp ComponentCatalog.h catalog.qrc)
target_include_directories(a2ui_component_registry PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(a2ui_component_registry PUBLIC a2ui_build_contract Qt5::Core Qt5::Widgets)
