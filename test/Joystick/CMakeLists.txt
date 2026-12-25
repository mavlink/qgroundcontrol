# ============================================================================
# Joystick Unit Tests
# Tests for joystick functionality using SDL virtual joysticks
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        MockJoystick.cc
        MockJoystick.h
        WheelJoystick.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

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
