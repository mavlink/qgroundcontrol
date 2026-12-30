# The states of src/Utilities/StateMachine that talk to a vehicle, and the machine that knows it
qgc_add_module(
    SOURCES
        RetryableRequestMessageState.cc
        RetryableRequestMessageState.h
        SendMavlinkCommandState.cc
        SendMavlinkCommandState.h
        VehicleMessageWaitState.cc
        VehicleMessageWaitState.h
        VehicleStateMachine.cc
        VehicleStateMachine.h
        VehicleWaitState.cc
        VehicleWaitState.h
        WaitForMavlinkMessageState.cc
        WaitForMavlinkMessageState.h
        WaitForParamResponseState.cc
        WaitForParamResponseState.h
)
