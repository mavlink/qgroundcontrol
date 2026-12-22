# ============================================================================
# MAVLink Unit Tests
# Tests for MAVLink protocol, status text handling, and message signing
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(Signing)

add_qgc_test_suites(
    EventHandlerTest
    HealthAndArmingCheckReportTest
    ImageProtocolManagerTest
    MAVLinkEnumsQmlTest
    MAVLinkStreamConfigTest
    QGCMAVLinkTest
    StatusTextHandlerTest
    SysStatusSensorInfoTest
    LABELS Unit MAVLink
)
