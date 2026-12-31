# ============================================================================
# Betaflight AutoPilot Plugin
# Betaflight-specific vehicle setup
# ============================================================================

qgc_add_module(
    SOURCES
        BetaflightAutoPilotPlugin.cc
        BetaflightAutoPilotPlugin.h
        BetaflightSafetyComponent.cc
        BetaflightSafetyComponent.h
)

qt_add_library(AutoPilotPluginsBetaflightModule STATIC)

qgc_add_qml_module(
    AutoPilotPluginsBetaflightModule
    URI QGroundControl.AutoPilotPlugins.Betaflight
    VERSION 1.0
    RESOURCE_PREFIX /qml
    DEPENDENCIES
        QGroundControl.AutoPilotPlugins.Common
    QML_FILES
        BetaflightSafetyRows.js
        BetaflightSafetyComponent.qml
    NO_PLUGIN
)
