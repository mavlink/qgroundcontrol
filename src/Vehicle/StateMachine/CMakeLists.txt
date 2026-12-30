# The states of src/Utilities/StateMachine that talk to a vehicle, and the machine that knows it
target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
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

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
