# ============================================================================
# Vehicle Parameters Subsystem
# Parameter loading, caching and writing, and the controller for setup pages
# ============================================================================

qgc_add_module(
    SOURCES
        ParameterQmlTypes.h
)

qt_add_library(
    QGCVehicleParameters STATIC
    BulkRefreshJob.cc
    ParameterManager.cc
)
target_sources(
    QGCVehicleParameters
    PUBLIC
        FILE_SET HEADERS
        FILES
            BulkRefreshJob.h
            ParameterManager.h
)
target_link_libraries(
    QGCVehicleParameters
    PUBLIC
        QGCComponentInformation
        QGCFactSystem
        QGCTiming
        QGCVehicleStateMachine
    PRIVATE
        QGCAppMessages
        QGCFileSystem
        QGCLinkManager
        QGCLoggingCategory
        QGCMath
        QGCVehicleFTP
)
set_property(
    TARGET QGCVehicleParameters
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCVehicleParameters)

add_subdirectory(Metadata)
add_subdirectory(UI)
