add_library(a2ui_feature_calculation STATIC
    CalculationWidgets.cpp CalculationWidgets.h
    CalculationRecord.cpp CalculationRecord.h
    CalculationService.cpp CalculationService.h
    CalculationRegistration.cpp CalculationRegistration.h
)
target_include_directories(a2ui_feature_calculation PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE "../common")
target_link_libraries(a2ui_feature_calculation PUBLIC a2ui_component_registry Qt5::Network)
