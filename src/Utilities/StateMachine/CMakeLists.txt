qt_add_library(
    QGCStateMachine STATIC
    QGCStateMachine.cc
    QGCStateMachineEvent.cc
    States/AsyncFunctionState.cc
    States/CompletionWaitState.cc
    States/DelayState.cc
    States/FunctionState.cc
    States/QGCFinalState.cc
    States/QGCState.cc
    States/WaitStateBase.cc
    Transitions/GuardedTransition.cc
    Transitions/MachineEventTransition.cc
    Transitions/RetryTransition.cc
)
set_target_properties(
    QGCStateMachine
    PROPERTIES
        AUTOMOC ON
)

target_link_libraries(
    QGCStateMachine
    PUBLIC
        Qt6::Core
        Qt6::StateMachine
        QGCTiming
    PRIVATE QGCLoggingCategory
)

target_sources(
    QGCStateMachine
    PUBLIC
        FILE_SET HEADERS
        FILES
            QGCStateMachine.h
            QGCStateMachineEvent.h
            Helpers/SignalSender.h
            States/AsyncFunctionState.h
            States/CompletionWaitState.h
            States/DelayState.h
            States/FunctionState.h
            States/QGCFinalState.h
            States/QGCState.h
            States/WaitStateBase.h
            Transitions/GuardedTransition.h
            Transitions/MachineEventTransition.h
            Transitions/RetryTransition.h
)
target_include_directories(
    QGCStateMachine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Helpers
        ${CMAKE_CURRENT_SOURCE_DIR}/States
        ${CMAKE_CURRENT_SOURCE_DIR}/Transitions
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
