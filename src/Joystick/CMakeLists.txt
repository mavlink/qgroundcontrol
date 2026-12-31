# ============================================================================
# Joystick Module
# Game controller and joystick input support
# ============================================================================

qgc_add_module(
    SOURCES
        Joystick.cc
        Joystick.h
        JoystickConfigController.cc
        JoystickConfigController.h
        JoystickManager.cc
        JoystickManager.h
)

target_sources(
    QGCCore
    PRIVATE
        JoystickSDL.cc
        JoystickSDL.h
)
