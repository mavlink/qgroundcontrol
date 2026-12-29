pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

QGCGroupBox {
    id: root

    property GPSReceiver receiver: QGroundControl.gpsManager.positionReceiver
    property PositionReceiverSettings settings: QGroundControl.settingsManager.positionReceiverSettings
    property alias serialPorts: connection.serialPorts
    property alias serialBaudRates: connection.serialBaudRates

    readonly property bool _inUse: settings.enabled.rawValue
    readonly property bool _editable: connection.editable

    heading: qsTr("Position Receiver")

    GPSFactSwitchField {
        fact: root.settings.enabled
        note: root.settings.enabled.shortDescription
        toggle.objectName: "positionReceiverEnabled"
    }

    GPSReceiverConnection {
        id: connection
        receiver: root.receiver
        namePrefix: "positionReceiver"
        visible: root._inUse
        passive: true
        connectionType: root.settings.connectionType
        tcpHost: root.settings.tcpHost
        tcpPort: root.settings.tcpPort
        udpPort: root.settings.udpPort
        bluetoothAddress: root.settings.bluetoothAddress
        bluetoothName: root.settings.bluetoothName
        serialDevice: root.settings.serialDevice
        serialBaudRate: root.settings.serialBaudRate
    }

    GPSFactSwitchField {
        fact: root.settings.sendCorrections
        note: root.settings.sendCorrections.shortDescription
        shown: root._inUse && root.receiver.effectiveConnectionType !== RTKSettings.Udp
        toggle.objectName: "positionReceiverSendCorrections"
        toggle.enabled: root._editable
    }

    GPSDescriptionLabel {
        visible: forgetDevice.visible
        text: qsTr("Automatic RTK base discovery skips %1 even when the position receiver is off.").arg(root.settings.serialDevice.rawValue)
    }

    GPSButton {
        id: forgetDevice
        objectName: "positionReceiverForgetDevice"
        Layout.fillWidth: false
        visible: root.receiver.serialSupported && root._editable && root.settings.serialDevice.rawValue !== ""
        text: qsTr("Forget device")
        onClicked: root.settings.serialDevice.rawValue = ""
    }

    GPSDescriptionLabel {
        objectName: "positionReceiverOutputNote"
        visible: root._inUse && root._editable
        text: qsTr("Use the manufacturer's tool to enable NMEA, u-blox UBX or Septentrio SBF position output. If a u-blox receiver reports no position, QGroundControl can set it up once connected.")
              + (connection.serialVisible ? " " + qsTr("Choose a baud rate or let Auto listen for up to 20 seconds.") : "")
    }

    GPSPositionReceiverStatus {
        receiver: root.receiver
        settings: root.settings
        heading: ""
        showBorder: false
    }
}
