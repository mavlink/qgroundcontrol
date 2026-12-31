# ============================================================================
# Firmware Plugin Module
# Provides autopilot-specific firmware handling and communication
# ============================================================================

qgc_add_module(
    SOURCES
        FirmwarePlugin.h
        FirmwarePluginFactory.cc
        FirmwarePluginFactory.h
        FirmwarePluginManager.cc
        FirmwarePluginManager.h
        Generic/FirmwarePlugin.cc
)

qt_add_library(QGCFirmwareFeatures STATIC)
target_sources(
    QGCFirmwareFeatures
    PUBLIC
        FILE_SET HEADERS
        FILES
            FirmwareFeatures.h
            FirmwarePluginInstanceData.h
)
target_link_libraries(QGCFirmwareFeatures PUBLIC QGCMAVLink)
set_property(
    TARGET QGCFirmwareFeatures
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCFirmwareFeatures)

# ----------------------------------------------------------------------------
# Firmware-Specific Plugins
# ----------------------------------------------------------------------------
add_subdirectory(APM)
add_subdirectory(Betaflight)
add_subdirectory(PX4)
