# ============================================================================
# MAVLink Signing Unit Tests
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    SigningTest
    LIGHTWEIGHT
    SigningStatusTest
    SEPARATE
    SigningControllerTest
    LABELS Unit MAVLink
)
add_qgc_test_suites(MockLinkSigningTest LABELS Integration Vehicle MAVLink)
