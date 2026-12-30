# ============================================================================
# State Machine Unit Tests
# Tests for state machine states and transitions
# ============================================================================

# ----------------------------------------------------------------------------
# Root-level tests
# ----------------------------------------------------------------------------
target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Helper Tests
# ----------------------------------------------------------------------------
target_sources(
    QGCUnitTests
    PRIVATE
        Helpers/SignalSenderShapes.cc
)

# ----------------------------------------------------------------------------
# State Tests
# ----------------------------------------------------------------------------
target_sources(
    QGCUnitTests
    PRIVATE
        states/StateTestCommon.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/states)

# ----------------------------------------------------------------------------
# Transition Tests
# ----------------------------------------------------------------------------
target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/transitions)

add_qgc_test_suites(
    states/AdditionalStatesCoverageTest
    LIGHTWEIGHT
        QGCStateMachineTest
        states/AsyncFunctionStateTest
        states/QGCStateTest
        states/WaitStateBaseTest
        transitions/MachineEventTransitionTest
        transitions/AdditionalTransitionsCoverageTest
    LABELS Unit Utilities
)
add_qgc_test_suites(
    states/RetryableRequestMessageStateTest
    states/SendMavlinkCommandStateTest
    states/VehicleMessageWaitStateTest
    LABELS Integration Vehicle Utilities
)
