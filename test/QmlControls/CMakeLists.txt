# ============================================================================
# QmlControls Unit Tests
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        TestDirtyObject.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    MapMarkerGroupingTest
    MapPositionTrackerTest
    ObjectItemModelBaseTest
    ObjectListModelBaseTest
    PreFlightCheckModelTest
    QGCCheckBoxSliderTest
    QGCComboBoxTest
    QGCFileDialogControllerTest
    QGCGeoBoundingCubeTest
    QmlObjectListModelTest
    QmlUnitsConversionTest
    RCToParamDialogControllerTest
    ScreenToolsControllerTest
    LABELS Unit
)
add_qgc_test(RCToParamDialogControllerVehicleTest LABELS Integration Vehicle)
add_qgc_test_suites(ScaleBarUnitsTest LABELS Unit)
