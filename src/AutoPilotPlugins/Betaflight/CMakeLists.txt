# ============================================================================
# Betaflight AutoPilot Plugin
# Betaflight-specific vehicle setup
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        BetaflightAutoPilotPlugin.cc
        BetaflightAutoPilotPlugin.h
        BetaflightSafetyComponent.cc
        BetaflightSafetyComponent.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

qt_add_library(AutoPilotPluginsBetaflightModule STATIC)

qt_add_qml_module(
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
