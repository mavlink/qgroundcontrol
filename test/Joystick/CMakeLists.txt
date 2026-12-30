# ============================================================================
# Joystick Unit Tests
# Tests for joystick functionality using SDL virtual joysticks
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        MockJoystick.cc
        MockJoystick.h
        StubJoystick.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    JoystickTest
    MockJoystickTest
    SDLTest
    LABELS Unit Joystick
    RESOURCE_LOCK Joystick
)
add_qgc_test_suites(
    JoystickConfigControllerTest
    JoystickVehicleTest
    LABELS Integration Joystick
    RESOURCE_LOCK Joystick
)
add_qgc_test_suites(JoystickManagerTest LABELS Unit Joystick RESOURCE_LOCK Joystick TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
