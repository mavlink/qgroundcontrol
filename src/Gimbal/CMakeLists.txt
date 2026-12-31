# ============================================================================
# Gimbal Module
# Camera gimbal control and stabilization
# ============================================================================

qgc_add_module(
    SOURCES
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
