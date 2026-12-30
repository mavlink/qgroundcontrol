# ============================================================================
# MAVLink Unit Tests
# Tests for MAVLink protocol, status text handling, and message signing
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(Signing)

add_qgc_test_suites(
    ImageProtocolManagerTest
    MAVLinkEnumsQmlTest
    LIGHTWEIGHT
        EventHandlerTest
        HealthAndArmingCheckReportTest
        QGCMAVLinkTest
        StatusTextHandlerTest
        SysStatusSensorInfoTest
    LABELS Unit MAVLink
)
