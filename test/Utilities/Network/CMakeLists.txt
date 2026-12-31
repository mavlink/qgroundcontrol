# ============================================================================
# Network Utilities Unit Tests
# Tests for networking helper functions
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LIGHTWEIGHT
        QGCNetworkAvailabilityMonitorTest
        QGCNetworkRedactionTest
    LABELS Unit Utilities
)
add_qgc_test_suites(QGCNetworkHelperTest LABELS Unit Utilities Network)

add_qgc_test_suites(LIGHTWEIGHT UdpForwarderTest LABELS Unit Utilities)
