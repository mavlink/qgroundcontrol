# ============================================================================
# Platform Utilities Unit Tests
# Tests for platform safety checks and environment setup
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        PlatformTest.cc
        PlatformTest.h
)

# RunGuard and SignalHandler only available on desktop platforms
if(NOT ANDROID AND NOT IOS)

endif()

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if(NOT ANDROID AND NOT IOS)
    add_qgc_test(PlatformTest LABELS Unit Utilities)
    add_qgc_test_suites(
        SignalHandlerTest
        LIGHTWEIGHT
        RunGuardTest
        LABELS Unit Utilities
    )
endif()
