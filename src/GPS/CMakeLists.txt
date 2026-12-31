# ============================================================================
# GPS Module
# QGCGPS owns the GPS services. The application supplies the vehicle bindings and the platform position source.
# ============================================================================

add_subdirectory(Core)

qt_add_library(
    QGCGPS STATIC
    GPSManager.cc
    GPSSettingsBindings.cc
)
target_sources(
    QGCGPS
    PUBLIC
        FILE_SET HEADERS
        FILES
            GPSManager.h
            GPSSettingsBindings.h
)
target_link_libraries(
    QGCGPS
    PUBLIC
        QGCComms
        QGCGeoMath
        QGCGPSCore
        QGCNetworkIO
        QGCNTRIPHttp
        QGCSettings
    PRIVATE
        QGCAppMessages
        QGCAudio
        QGCFileSystem
        QGCLinkManager
        QGCLoggingCategory
        QGCNetwork
)
set_property(
    TARGET QGCGPS
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
qgc_add_module(
    SOURCES
        GPSServicesQmlTypes.h
)
target_link_libraries(
    QGCCore
    PUBLIC QGCGPS
    PRIVATE GPSModule
)

add_subdirectory(Corrections)
add_subdirectory(NTRIP)
add_subdirectory(Positioning)
add_subdirectory(Receiver)
add_subdirectory(Qml)
