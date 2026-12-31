# ============================================================================
# AutoPilot Plugins Module
# Provides autopilot-specific UI and configuration handling
# ============================================================================

target_sources(
    QGCVehicle
    PRIVATE
        Common/AutoPilotPlugin.cc
        Common/VehicleComponent.cc
    PUBLIC
        FILE_SET autopilot
        TYPE HEADERS
        FILES
            AutoPilotPlugin.h
            VehicleComponent.h
            VehicleSummaryItem.h
)

qgc_add_module(
    SOURCES
        AutoPilotQmlTypes.h
        Generic/GenericAutoPilotPlugin.cc
        Generic/GenericAutoPilotPlugin.h
)
target_include_directories(QGCCore PUBLIC Generic)

# ----------------------------------------------------------------------------
# Autopilot-Specific Plugins
# ----------------------------------------------------------------------------
add_subdirectory(Common)
add_subdirectory(APM)
add_subdirectory(Betaflight)
add_subdirectory(PX4)
