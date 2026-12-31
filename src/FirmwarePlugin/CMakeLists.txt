# ============================================================================
# Firmware Plugin Module
# Provides autopilot-specific firmware handling and communication
# ============================================================================

qgc_add_module(
    SOURCES
        FirmwarePlugin.cc
        FirmwarePlugin.h
        FirmwarePluginFactory.cc
        FirmwarePluginFactory.h
        FirmwarePluginManager.cc
        FirmwarePluginManager.h
        ParameterMetaData.cc
        ParameterMetaData.h
)

# ----------------------------------------------------------------------------
# Firmware-Specific Plugins
# ----------------------------------------------------------------------------
add_subdirectory(APM)
add_subdirectory(Betaflight)
add_subdirectory(PX4)
