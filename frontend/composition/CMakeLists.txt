add_library(a2ui_composition STATIC
    CompositionClient.cpp
    CompositionClient.h
    SurfaceCompileClient.cpp
    SurfaceCompileClient.h
    LayoutPlanBuilder.cpp
    LayoutPlanBuilder.h
    SurfaceDocumentClient.cpp
    SurfaceDocumentClient.h
    WorkspaceController.cpp
    WorkspaceController.h
    SurfaceRenderer.cpp
    SurfaceRenderer.h
    SurfaceValidator.cpp
    SurfaceValidator.h
)
target_include_directories(a2ui_composition PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(a2ui_composition PUBLIC
    a2ui_component_registry
    a2ui_build_contract
    Qt5::Core
    Qt5::Widgets
    Qt5::Network
)
