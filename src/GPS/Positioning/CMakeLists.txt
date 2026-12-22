# ============================================================================
# Positioning Module
# GPS observations, source health, GCS position source selection policy, and the platform source
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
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
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if(WIN32)
    target_sources(
        ${CMAKE_PROJECT_NAME}
        PRIVATE
            WindowsLocationAccess.cc
            WindowsLocationAccess.h
    )
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE runtimeobject)
endif()
