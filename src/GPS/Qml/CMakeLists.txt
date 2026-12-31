# ============================================================================
# GPS QML Module
# Shared GPS components, and the QML types of QGCGPSCore's value types, which build without QML. The GPS services
# register their own types in the application module.
# ============================================================================

qt_add_library(GPSModule STATIC)

qgc_add_qml_module(
    GPSModule
    URI QGroundControl.GPS
    VERSION 1.0
    RESOURCE_PREFIX /qml
    SOURCES
        GPSQmlTypes.h
    DEPENDENCIES
        QtPositioning
    QML_FILES
        Analyze/GNSSPage.qml
        Analyze/GPSFixTimeline.qml
        Analyze/GPSHistoryChart.qml
        Analyze/GPSRecordings.qml
        Controls/GPSButton.qml
        Controls/GPSDescriptionLabel.qml
        Controls/GPSFactComboField.qml
        Controls/GPSFactField.qml
        Controls/GPSFactSwitchField.qml
        Controls/GPSFactTextField.qml
        Controls/GPSField.qml
        Controls/GPSNoteLabel.qml
        Controls/GPSPasswordField.qml
        Controls/GPSWrappingRow.qml
        Corrections/CorrectionsStatus.qml
        Corrections/CorrectionsVehicles.qml
        Corrections/RTCMMessageChips.qml
        NTRIP/NTRIPConnectionStatus.qml
        NTRIP/NTRIPMountpointBrowser.qml
        NTRIP/NTRIPMountpointFilter.qml
        NTRIP/NTRIPMountpointList.qml
        NTRIP/NTRIPSavedCasters.qml
        Receiver/GcsPositionStatus.qml
        Receiver/GPSBaseEcef.qml
        Receiver/GPSBasePositionPreview.qml
        Receiver/GPSBaseSites.qml
        Receiver/GPSConnectionDetails.qml
        Receiver/GPSDuration.js
        Receiver/GPSPositionReceiver.qml
        Receiver/GPSPositionReceiverStatus.qml
        Receiver/GPSReceiverBluetoothDevice.qml
        Receiver/GPSReceiverConnectButton.qml
        Receiver/GPSReceiverConnection.qml
        Receiver/GPSReceiverRecording.qml
        Receiver/GPSReceiverSerialPort.qml
        Receiver/GPSReceiverSettings.qml
        Receiver/GPSReceiverStatus.qml
        Receiver/GPSReceiverSurveyProgress.qml
        Receiver/GPSSiteAverager.qml
        Receiver/GPSSiteSaveButton.qml
        Satellites/GPSConstellationCounts.qml
        Satellites/GPSConstellationPalette.qml
        Satellites/GPSSatelliteCharts.qml
        Satellites/GPSSatelliteView.qml
        Satellites/GPSSkyPlot.qml
)

target_link_libraries(
    GPSModule
    PRIVATE
        Qt6::Qml
        QGCGPSCore
)

qt_add_resources(
    GPSModule gps_qmlimages
    PREFIX "/qmlimages"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/Images"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/Images/GPS.svg"
        "${CMAKE_CURRENT_SOURCE_DIR}/Images/GPSAuthentication.svg"
        "${CMAKE_CURRENT_SOURCE_DIR}/Images/GPSInterference.svg"
)

qgc_configure_local_targets()
