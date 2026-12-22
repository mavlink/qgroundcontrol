# ============================================================================
# Network Utilities Unit Tests
# Tests for networking helper functions
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    QGCNetworkAvailabilityMonitorTest
    QGCNetworkRedactionTest
    LABELS Unit Utilities
)
add_qgc_test_suites(QGCNetworkHelperTest LABELS Unit Utilities Network)

add_qgc_test_suites(UdpForwarderTest LABELS Unit Utilities)
