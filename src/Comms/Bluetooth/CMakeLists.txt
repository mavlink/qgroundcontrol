target_link_libraries(QGCCore PRIVATE Qt6::Bluetooth)

qgc_add_module(
    SOURCES
        BluetoothBleWorker.cc
        BluetoothBleWorker.h
        BluetoothClassicWorker.cc
        BluetoothClassicWorker.h
        BluetoothConfiguration.cc
        BluetoothConfiguration.h
        BluetoothDeviceReservation.cc
        BluetoothDeviceReservation.h
        BluetoothLink.cc
        BluetoothLink.h
        BluetoothWorker.cc
        BluetoothWorker.h
)
