# Local GPS receiver: sessions, connection policy, base sites, and the receiver's status Facts.
target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        GPSBluetoothDiscovery.cc
        GPSBluetoothDiscovery.h
        GPSBluetoothLink.cc
        GPSBluetoothLink.h
        GPSReceiver.cc
        GPSReceiver.h
        GPSReceiverBluetooth.cc
        GPSReceiverBluetooth.h
        GPSReceiverConnectionPolicy.cc
        GPSReceiverConnectionPolicy.h
        GPSReceiverConnector.h
        GPSReceiverDiagnostics.cc
        GPSReceiverDiagnostics.h
        GPSReceiverFactGroup.cc
        GPSReceiverFactGroup.h
        GPSReceiverMemory.cc
        GPSReceiverMemory.h
        GPSReceiverMessages.cc
        GPSReceiverMessages.h
        GPSReceiverRecorder.cc
        GPSReceiverRecorder.h
        GPSReceiverSerialPorts.cc
        GPSReceiverSerialPorts.h
        GPSReceiverSession.cc
        GPSReceiverSession.h
        GPSFixedBaseEcef.cc
        GPSFixedBaseEcef.h
        GPSSiteAveraging.cc
        GPSSiteAveraging.h
        GPSSolutionHistory.cc
        GPSSolutionHistory.h
        RTKBaseSite.cc
        RTKBaseSite.h
)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

qt_add_resources(
    ${CMAKE_PROJECT_NAME} json_gps
    PREFIX "/json/GPS"
    FILES
        GPSReceiverFact.json
)
