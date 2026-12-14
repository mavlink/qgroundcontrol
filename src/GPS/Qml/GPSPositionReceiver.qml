pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

QGCGroupBox {
    id: root

    property GPSReceiver receiver: QGroundControl.gpsManager.positionReceiver
    property PositionReceiverSettings settings: QGroundControl.settingsManager.positionReceiverSettings
    property list<gpsSerialPortEntry> serialPorts: root.receiver.serialPortEntries
    property list<int> serialBaudRates: root.receiver.serialBaudRates

    readonly property bool _inUse: settings.enabled.rawValue
    // A pending automatic reconnect keeps the saved connection; stop it before editing.
    readonly property bool _editable: !receiver.hasReceiver && !receiver.reconnecting
    readonly property bool _udp: receiver.effectiveConnectionType === RTKSettings.Udp
    readonly property bool _tcp: receiver.effectiveConnectionType === RTKSettings.Tcp
    readonly property bool _serial: receiver.effectiveConnectionType === RTKSettings.Serial

    heading: qsTr("Position Receiver")

    GPSFactSwitchField {
        fact: root.settings.enabled
        note: root.settings.enabled.shortDescription
        toggle.objectName: "positionReceiverEnabled"
    }

    GPSFactComboField {
        fact: root.settings.connectionType
        shown: root._inUse
        comboBox.objectName: "positionReceiverConnectionType"
        comboBox.enabled: root._editable

        GPSNoteLabel {
            objectName: "positionReceiverTcpOnly"
            visible: !root.receiver.serialSupported && root.settings.connectionType.rawValue === RTKSettings.Serial
            text: qsTr("Serial receivers are not supported on this platform, so the receiver connects over TCP.")
        }
    }

    GPSFactTextField {
        objectName: "positionReceiverTcpHost"
        fact: root.settings.tcpHost
        enabled: root._editable
        shown: root._inUse && root._tcp
    }

    GPSFactTextField {
        objectName: "positionReceiverTcpPort"
        fact: root.settings.tcpPort
        enabled: root._editable
        shown: root._inUse && root._tcp
        note: qsTr("Connect to a receiver or a serial-to-TCP bridge already running at the receiver's baud rate.")
    }

    GPSFactTextField {
        objectName: "positionReceiverUdpPort"
        fact: root.settings.udpPort
        enabled: root._editable
        shown: root._inUse && root._udp
        note: root.settings.udpPort.shortDescription
    }

    GPSReceiverSerialPort {
        id: serialPort
        objectName: "positionReceiverSerialPort"
        Layout.minimumWidth: 0
        visible: root._inUse && root.receiver.serialSupported && root._serial
        deviceFact: root.settings.serialDevice
        baudFact: root.settings.serialBaudRate
        serialPorts: root.serialPorts
        serialBaudRates: root.serialBaudRates
        editable: root._editable
    }

    GPSNoteLabel {
        visible: forgetDevice.visible
        text: qsTr("Automatic RTK base discovery skips %1 even when the position receiver is off.").arg(root.settings.serialDevice.rawValue)
    }

    QGCButton {
        id: forgetDevice
        objectName: "positionReceiverForgetDevice"
        visible: root.receiver.serialSupported && root._editable && root.settings.serialDevice.rawValue !== ""
        text: qsTr("Forget device")
        onClicked: root.settings.serialDevice.rawValue = ""
    }

    GPSNoteLabel {
        objectName: "positionReceiverOutputNote"
        visible: root._inUse && root._editable
        text: qsTr("Use the manufacturer's tool to enable NMEA, u-blox UBX or Septentrio SBF position output.")
              + (serialPort.visible ? " " + qsTr("Choose a baud rate or let Auto listen for up to 20 seconds.") : "")
    }

    GPSPositionReceiverStatus {
        receiver: root.receiver
        settings: root.settings
        heading: ""
        showBorder: false
    }
}
