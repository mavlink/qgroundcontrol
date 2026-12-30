# Keep the resource available in builds without serial links as well.
qt_add_resources(
    QGCCore json_comm
    PREFIX "/json"
    FILES
        USBBoardInfo.json
)

if(QGC_NO_SERIAL_LINK)
    target_compile_definitions(QGCCore PRIVATE QGC_NO_SERIAL_LINK)
    return()
endif()

qgc_add_module(
    SOURCES
        QGCSerialPortInfo.cc
        QGCSerialPortInfo.h
        SerialAutoConnect.cc
        SerialAutoConnect.h
        SerialLink.cc
        SerialLink.h
        SerialPortManager.cc
        SerialPortManager.h
)

if(NOT ANDROID)
    target_link_libraries(QGCCore PRIVATE Qt6::SerialPort)
endif()
