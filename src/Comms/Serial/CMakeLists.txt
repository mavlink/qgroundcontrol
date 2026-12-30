# Keep the resource available in builds without serial links as well.
qt_add_resources(
    QGCComms json_comm
    PREFIX "/json"
    FILES
        USBBoardInfo.json
)
qgc_configure_local_targets()

if(QGC_NO_SERIAL_LINK)
    target_compile_definitions(QGCComms PUBLIC QGC_NO_SERIAL_LINK)
    return()
endif()

target_sources(
    QGCComms
    PRIVATE
        QGCSerialPortInfo.cc
        SerialAutoConnect.cc
        SerialLink.cc
        SerialPortManager.cc
    PUBLIC
        FILE_SET serial
        TYPE HEADERS
        FILES
            QGCSerialPortInfo.h
            SerialAutoConnect.h
            SerialLink.h
            SerialPortManager.h
)
target_link_libraries(
    QGCComms
    PRIVATE
        QGCParsing
        QGCClock
)
if(ANDROID)
    target_link_libraries(QGCComms PUBLIC QGCAndroidSerialPort)
else()
    target_link_libraries(QGCComms PUBLIC Qt6::SerialPort)
endif()
