# ============================================================================
# Firmware Plugin Module
# Provides autopilot-specific firmware handling and communication
# ============================================================================

target_sources(
    QGCVehicle
    PRIVATE
        FirmwarePluginFactory.cc
        FirmwarePluginManager.cc
        Generic/FirmwarePlugin.cc
    PUBLIC
        FILE_SET firmware
        TYPE HEADERS
        FILES
            FirmwarePlugin.h
            FirmwarePluginFactory.h
            FirmwarePluginManager.h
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
qgc_configure_local_targets()

# ----------------------------------------------------------------------------
# Firmware-Specific Plugins
# ----------------------------------------------------------------------------
add_subdirectory(APM)
add_subdirectory(Betaflight)
add_subdirectory(PX4)
