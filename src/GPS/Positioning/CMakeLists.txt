# ============================================================================
# Positioning Module
# GPS observations, source health, GCS position source selection policy, and the platform source
# ============================================================================

target_sources(
    QGCGPS
    PRIVATE
        DeviceSatellites.cc
        GPSObservation.cc
        GPSSatelliteSummary.cc
        GPSSourceHealth.cc
        PositionManager.cc
    PUBLIC
        FILE_SET positioning
        TYPE HEADERS
        FILES
            DeviceSatellites.h
            GPSEllipsoidCoordinate.h
            GPSObservation.h
            GPSSatelliteSummary.h
            GPSSourceHealth.h
            PositionManager.h
)

if(WIN32)
    target_sources(
        QGCGPS
        PRIVATE
            WindowsLocationAccess.cc
            WindowsLocationAccess.h
    )
    target_link_libraries(QGCGPS PRIVATE runtimeobject)
endif()
