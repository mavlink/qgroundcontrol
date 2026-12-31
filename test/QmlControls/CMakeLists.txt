# ============================================================================
# QmlControls Unit Tests
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(FactValueGridTest LABELS Unit StockUI)
add_qgc_test_suites(
    PreFlightCheckModelTest
    QGCCheckBoxSliderTest
    QGCComboBoxTest
    QGCFileDialogControllerTest
    QGroundControlQmlGlobalTest
    QmlUnitsConversionTest
    RCToParamDialogControllerTest
    ScreenToolsControllerTest
    LIGHTWEIGHT
        MapMarkerGroupingTest
        MapPositionTrackerTest
        QGCGeoBoundingCubeTest
    LABELS Unit
)
add_qgc_test(RCToParamDialogControllerVehicleTest LABELS Integration Vehicle)
add_qgc_test_suites(ScaleBarUnitsTest LABELS Unit)
