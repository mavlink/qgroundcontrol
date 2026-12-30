# ============================================================================
# Gimbal Module
# Camera gimbal control and stabilization
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        Gimbal.cc
        Gimbal.h
        GimbalController.cc
        GimbalController.h
)

# ----------------------------------------------------------------------------
# Gimbal Configuration Resources
# ----------------------------------------------------------------------------
qt_add_resources(
    QGCCore json_gimbal
    PREFIX "/json/Vehicle"
    FILES
        GimbalFact.json
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
