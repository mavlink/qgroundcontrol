# ============================================================================
# Mission Manager Unit Tests
# Tests for mission planning, waypoints, and flight plan management
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        MissionControllerManagerTest.cc
        MissionControllerManagerTest.h
        MissionControllerTestBase.cc
        MissionControllerTestBase.h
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
    ${_qgc_test_target}
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------
qt_add_resources(
    QGCUnitTests "MissionManagerTest_res"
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
    QGCUnitTests "MissionManagerTest_res1"
    PREFIX "/qml"
    FILES
        MissionCommandTreeEditorTestWindow.qml
)

set(_manualTestPlansDir "${CMAKE_CURRENT_SOURCE_DIR}/../plans")
file(GLOB _manualTestPlans CONFIGURE_DEPENDS "${_manualTestPlansDir}/*.plan")
qt_add_resources(
    QGCUnitTests "MissionManagerTest_manualTestPlans"
    PREFIX "/unittest/manualTestPlans"
    BASE "${_manualTestPlansDir}"
    FILES
        ${_manualTestPlans}
)

add_qgc_test_suites(
    CameraCalcTest
    CameraSectionTest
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
    LIGHTWEIGHT CameraSpecTest
    LABELS Unit MissionManager
)
add_qgc_test_suites(
    GeoFenceControllerTest
    MissionControllerFlightPathTest
    MissionControllerHomeTest
    MissionControllerSplineTest
    MissionControllerTakeoffTest
    MissionControllerTest
    MissionManagerTest
    MissionSightTest
    PlanMasterControllerTest
    TerrainProfileTest
    LABELS Integration MissionManager
)
add_qgc_test_suites(MissionCommandTreeEditorTest LABELS Integration MissionManager TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED} PROCESSORS 2)
