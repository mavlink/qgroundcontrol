# ============================================================================
# Joystick Unit Tests
# Tests for joystick functionality using SDL virtual joysticks
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        JoystickTest.cc
        JoystickTest.h
        JoystickConfigControllerTest.cc
        JoystickConfigControllerTest.h
        JoystickManagerTest.cc
        JoystickManagerTest.h
        JoystickVehicleTest.cc
        JoystickVehicleTest.h
        MockJoystick.cc
        MockJoystick.h
        MockJoystickTest.cc
        MockJoystickTest.h
        SDLTest.cc
        SDLTest.h
        WheelJoystick.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(JoystickTest LABELS Unit Joystick RESOURCE_LOCK Joystick)
add_qgc_test(JoystickConfigControllerTest LABELS Integration Joystick RESOURCE_LOCK Joystick)
add_qgc_test(JoystickManagerTest LABELS Unit Joystick RESOURCE_LOCK Joystick TIMEOUT ${QGC_TEST_TIMEOUT_EXTENDED})
add_qgc_test(JoystickVehicleTest LABELS Integration Joystick RESOURCE_LOCK Joystick)
add_qgc_test(MockJoystickTest LABELS Unit Joystick RESOURCE_LOCK Joystick)
add_qgc_test(SDLTest LABELS Unit Joystick RESOURCE_LOCK Joystick)
