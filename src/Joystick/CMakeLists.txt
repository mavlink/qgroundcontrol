# ============================================================================
# Joystick Module
# Game controller and joystick input support
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        Joystick.cc
        Joystick.h
        JoystickManager.cc
        JoystickManager.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_sources(
    QGCCore
    PRIVATE
        JoystickSDL.cc
        JoystickSDL.h
)
