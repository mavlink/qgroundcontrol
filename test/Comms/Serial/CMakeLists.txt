target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    LIGHTWEIGHT
        QGCSerialPortInfoTest
        SerialAutoConnectTest
    SEPARATE SerialPortManagerTest
    LABELS Unit Comms
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_qgc_test_suites(SEPARATE SerialWorkerTest LABELS Unit Comms)
endif()

add_qgc_test_suites(SerialSettingsTest LABELS Unit Comms)
