target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(
    QGCSerialPortInfoTest
    SerialAutoConnectTest
    SerialPortManagerTest
    LABELS Unit Comms
)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_qgc_test_suites(SerialWorkerTest LABELS Unit Comms)
endif()

add_qgc_test_suites(SerialSettingsTest LABELS Unit Comms)
