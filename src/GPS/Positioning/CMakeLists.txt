# ============================================================================
# Positioning Module
# GPS observations, source health, GCS position source selection policy, and the platform source
# ============================================================================

qgc_add_module(
    SOURCES
        DeviceSatellites.cc
        DeviceSatellites.h
        GPSEllipsoidCoordinate.h
        GPSObservation.cc
        GPSObservation.h
        GPSSatelliteSummary.cc
        GPSSatelliteSummary.h
        GPSSourceHealth.cc
        GPSSourceHealth.h
        PositionManager.cc
        PositionManager.h
)

if(WIN32)
    target_sources(
        QGCCore
        PRIVATE
            WindowsLocationAccess.cc
            WindowsLocationAccess.h
    )
    target_link_libraries(QGCCore PRIVATE runtimeobject)
endif()
