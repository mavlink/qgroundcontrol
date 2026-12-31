# Local GPS receiver: sessions, connection policy, base sites, and the receiver's status Facts.
target_sources(
    QGCGPS
    PRIVATE
        GPSBluetoothDiscovery.cc
        GPSBluetoothLink.cc
        GPSReceiver.cc
        GPSReceiverBluetooth.cc
        GPSReceiverConnectionPolicy.cc
        GPSReceiverDiagnostics.cc
        GPSReceiverFactGroup.cc
        GPSReceiverMemory.cc
        GPSReceiverMessages.cc
        GPSReceiverRecorder.cc
        GPSReceiverSerialPorts.cc
        GPSReceiverSession.cc
        GPSFixedBaseEcef.cc
        GPSSiteAveraging.cc
        GPSSolutionHistory.cc
    PUBLIC
        FILE_SET receiver
        TYPE HEADERS
        FILES
            GPSBluetoothDiscovery.h
            GPSBluetoothLink.h
            GPSReceiver.h
            GPSReceiverBluetooth.h
            GPSReceiverConnectionPolicy.h
            GPSReceiverConnector.h
            GPSReceiverDiagnostics.h
            GPSReceiverFactGroup.h
            GPSReceiverMemory.h
            GPSReceiverMessages.h
            GPSReceiverRecorder.h
            GPSReceiverSerialPorts.h
            GPSReceiverSession.h
            GPSFixedBaseEcef.h
            GPSSiteAveraging.h
            GPSSolutionHistory.h
)

qt_add_resources(
    QGCGPS json_gps
    PREFIX "/json/GPS"
    FILES
        GPSReceiverFact.json
)
qgc_configure_local_targets()
