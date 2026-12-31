# ============================================================================
# Firmware Plugin Module
# Provides autopilot-specific firmware handling and communication
# ============================================================================

qgc_add_module(
    SOURCES
        FirmwareFeatures.h
        FirmwarePlugin.h
        FirmwarePluginFactory.cc
        FirmwarePluginFactory.h
        FirmwarePluginInstanceData.h
        FirmwarePluginManager.cc
        FirmwarePluginManager.h
        Generic/FirmwarePlugin.cc
)

# ----------------------------------------------------------------------------
# Firmware-Specific Plugins
# ----------------------------------------------------------------------------
add_subdirectory(APM)
add_subdirectory(Betaflight)
add_subdirectory(PX4)
