target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(VehicleStatesTest LABELS Unit Vehicle)
add_qgc_test_suites(
    RetryableRequestMessageStateTest
    SendMavlinkCommandStateTest
    VehicleMessageWaitStateTest
    LABELS Integration Vehicle
)
