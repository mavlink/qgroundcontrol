# ============================================================================
# Mission Manager Unit Tests
# Tests for mission planning, waypoints, and flight plan management
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        MissionControllerManagerTest.cc
        MissionControllerManagerTest.h
        SectionTest.cc
        SectionTest.h
        TransectStyleComplexItemTestBase.cc
        TransectStyleComplexItemTestBase.h
        VisualMissionItemTest.cc
        VisualMissionItemTest.h
)

# File-scope `using namespace TestFixtures;` would leak into later sources of a unity unit.
set_source_files_properties(
    FWLandingPatternTest.cc
    LandingComplexItemTest.cc
    MissionControllerTest.cc
    MissionItemTest.cc
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------
qt_add_resources(
    ${CMAKE_PROJECT_NAME} "MissionManagerTest_res"
    PREFIX "/unittest"
    FILES
        MissionPlanner.waypoints
        MissionPlanner.waypoints.txt
        PolygonAreaTest.kml
        PolygonBadCoordinatesNode.kml
        PolygonBadXml.kml
        PolygonGood.kml
        PolygonMissingNode.kml
        SectionTest.plan
        UT-MavCmdInfoCommon.json
        UT-MavCmdInfoFixedWing.json
        UT-MavCmdInfoMultiRotor.json
        UT-MavCmdInfoRover.json
        UT-MavCmdInfoSub.json
        UT-MavCmdInfoVTOL.json
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} "MissionManagerTest_res1"
    PREFIX "/qml"
    FILES
        MissionCommandTreeEditorTestWindow.qml
)

set(_manualTestPlansDir "${CMAKE_CURRENT_SOURCE_DIR}/../plans")
file(GLOB _manualTestPlans CONFIGURE_DEPENDS "${_manualTestPlansDir}/*.plan")
qt_add_resources(
    ${CMAKE_PROJECT_NAME} "MissionManagerTest_manualTestPlans"
    PREFIX "/unittest/manualTestPlans"
    BASE "${_manualTestPlansDir}"
    FILES
        ${_manualTestPlans}
)

# TODO: Enable QML module for mission manager tests
# qt_add_library(MissionManagerTestModule STATIC)
#
# qt_add_qml_module(MissionManagerTestModule
#     URI QGroundControl.Test.MissionManager
#     VERSION 1.0
#     RESOURCE_PREFIX /unittest
#     QML_FILES
#         MissionCommandTreeEditorTestWindow.qml
#     NO_PLUGIN
# )
#
# target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE MissionManagerTestModule)

add_qgc_test_suites(
    CameraCalcTest
    CameraSectionTest
    CameraSpecTest
    CorridorScanComplexItemTest
    FWLandingPatternTest
    LandingComplexItemTest
    MissionCommandTreeTest
    MissionItemTest
    MissionSettingsTest
    QGCMapPolygonTest
    QGCMapPolylineTest
    RallyPointTest
    SimpleMissionItemTest
    SpeedSectionTest
    StructureScanComplexItemTest
    SurveyComplexItemTest
    TransectStyleComplexItemTest
    LABELS Unit MissionManager
)
add_qgc_test_suites(
    GeoFenceControllerTest
    MissionControllerTest
    MissionManagerTest
    PlanMasterControllerTest
    LABELS Integration MissionManager
)
add_qgc_test_suites(MissionCommandTreeEditorTest LABELS Integration MissionManager TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
