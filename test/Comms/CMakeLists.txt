# ============================================================================
# Communications Unit Tests
# Tests for serial port detection and communication links
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(Bluetooth)

add_qgc_test_suites(LinkConfigurationTest LABELS Unit Comms)
add_qgc_test_suites(LinkManagerTest LABELS Integration Comms)
add_qgc_test_suites(
    LIGHTWEIGHT
        LogReplayLinkControllerTest
        LogReplayLinkTest
        MockLinkTest
        TCPLinkTest
    LABELS Unit Comms
)
add_qgc_test_suites(
    MAVLinkSystemIdTest
    MAVLinkV1TrafficTest
    MockLinkTransferTest
    LABELS Integration Comms
)
if(NOT QGC_NO_SERIAL_LINK)
    add_subdirectory(Serial)
endif()
