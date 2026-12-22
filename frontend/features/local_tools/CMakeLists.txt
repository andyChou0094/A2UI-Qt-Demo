add_library(a2ui_feature_local_tools STATIC
    LocalToolWidgets.cpp LocalToolWidgets.h
    LocalToolsRegistration.cpp LocalToolsRegistration.h
)
target_include_directories(a2ui_feature_local_tools PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "../common")
target_link_libraries(a2ui_feature_local_tools PUBLIC a2ui_component_registry)
