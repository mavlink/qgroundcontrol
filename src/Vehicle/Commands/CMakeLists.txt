qt_add_library(
    QGCVehicleCommands STATIC
    MavCommandQueue.cc
    MessageIntervalManager.cc
    RequestMessageCoordinator.cc
)
target_sources(
    QGCVehicleCommands
    PUBLIC
        FILE_SET HEADERS
        FILES
            MavCommandQueue.h
            MavCommandTransport.h
            MessageIntervalManager.h
            RequestMessageCoordinator.h
            VehicleTypes.h
)
target_link_libraries(
    QGCVehicleCommands
    PUBLIC
        QGCMAVLink
        QGCTiming
    PRIVATE
        QGCAppMessages
        QGCCoordinateUnits
        QGCFirmwareFeatures
        QGCLinkManager
        QGCLoggingCategory
)
set_property(
    TARGET QGCVehicleCommands
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCVehicleCommands)
qgc_configure_local_targets()
