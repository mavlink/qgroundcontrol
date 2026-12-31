qt_add_library(
    QGCVehicleStateMachine STATIC
    RetryableRequestMessageState.cc
    SendMavlinkCommandState.cc
    VehicleMessageWaitState.cc
    VehicleStateMachine.cc
    VehicleWaitState.cc
    WaitForMavlinkMessageState.cc
    WaitForParamResponseState.cc
)
target_sources(
    QGCVehicleStateMachine
    PUBLIC
        FILE_SET HEADERS
        FILES
            RetryableRequestMessageState.h
            SendMavlinkCommandState.h
            VehicleMessageWaitState.h
            VehicleStateContext.h
            VehicleStateMachine.h
            VehicleWaitState.h
            WaitForMavlinkMessageState.h
            WaitForParamResponseState.h
)
target_link_libraries(
    QGCVehicleStateMachine
    PUBLIC
        QGCStateMachine
        QGCVehicleCommands
    PRIVATE QGCLoggingCategory
)
set_property(
    TARGET QGCVehicleStateMachine
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCVehicleStateMachine)
qgc_configure_local_targets()
