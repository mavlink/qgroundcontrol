target_sources(
    QGCComms
    PRIVATE
        BluetoothBleWorker.cc
        BluetoothBleWorker.h
        BluetoothClassicWorker.cc
        BluetoothClassicWorker.h
        BluetoothConfiguration.cc
        BluetoothDeviceReservation.cc
        BluetoothLink.cc
        BluetoothWorker.cc
        BluetoothWorker.h
    PUBLIC
        FILE_SET bluetooth
        TYPE HEADERS
        FILES
            BluetoothConfiguration.h
            BluetoothDeviceReservation.h
            BluetoothLink.h
)
target_link_libraries(
    QGCComms
    PUBLIC Qt6::Bluetooth
    PRIVATE Qt6::Concurrent
)
