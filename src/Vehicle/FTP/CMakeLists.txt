qt_add_library(QGCVehicleFTP STATIC FTPManager.cc)
target_sources(
    QGCVehicleFTP
    PUBLIC
        FILE_SET HEADERS
        FILES
            FTPManager.h
)
target_link_libraries(
    QGCVehicleFTP
    PUBLIC
        QGCMAVLink
        QGCTiming
        QGCVehicleCommands
    PRIVATE
        QGCFileSystem
        QGCLinkManager
        QGCLoggingCategory
)
set_property(
    TARGET QGCVehicleFTP
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCVehicleFTP)
qgc_configure_local_targets()
