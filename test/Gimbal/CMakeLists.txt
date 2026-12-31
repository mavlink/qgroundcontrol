# ============================================================================
# Gimbal Unit Tests
# Tests for GimbalController / Gimbal against MockLinkGimbal
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        GimbalControllerTestBase.cc
        GimbalControllerTestBase.h
)

# Shares file-local constants with GimbalControllerBasicsTest.cc, so it cannot share a unity unit.
set_source_files_properties(
    GimbalControllerDeltaYawTest.cc
    TARGET_DIRECTORY
    ${_qgc_test_target}
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(GimbalControllerBasicsTest LABELS Integration Vehicle Joystick RESOURCE_LOCK Joystick)
add_qgc_test_suites(
    GimbalControllerDeltaYawTest
    GimbalControllerDiscoveryTest
    LABELS Integration Vehicle
)
