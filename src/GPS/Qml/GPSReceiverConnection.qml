pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Connection fields shared by the RTK and position receiver settings.
ColumnLayout {
    id: root

    required property GPSReceiver receiver
    required property string namePrefix
    required property bool passive
    required property Fact connectionType
    required property Fact tcpHost
    required property Fact tcpPort
    required property Fact udpPort
    required property Fact bluetoothAddress
    required property Fact bluetoothName
    required property Fact serialDevice
    required property Fact serialBaudRate
    property list<gpsSerialPortEntry> serialPorts: receiver.serialPortEntries
    property list<int> serialBaudRates: receiver.serialBaudRates
    property alias anyDeviceLabel: serialPort.anyDeviceLabel
    readonly property bool serialVisible: serialPort.visible
    // A pending automatic reconnect keeps the saved connection until the user disconnects.
    readonly property bool editable: !receiver.hasReceiver && !receiver.reconnecting
    readonly property bool _bluetooth: receiver.effectiveConnectionType === RTKSettings.Bluetooth
    readonly property bool _tcp: receiver.effectiveConnectionType === RTKSettings.Tcp

    Layout.minimumWidth: 0
    Layout.fillWidth: true
    spacing: ScreenTools.defaultFontPixelHeight / 2

    GPSFactComboField {
        fact: root.connectionType
        comboBox.objectName: root.namePrefix + "ConnectionType"
        comboBox.enabled: root.editable

        GPSNoteLabel {
            objectName: root.namePrefix + "TcpOnly"
            visible: !root.receiver.serialSupported && root.connectionType.rawValue === RTKSettings.Serial
            text: qsTr("Serial receivers are not supported on this platform, so the receiver connects over TCP.")
        }
    }

    GPSFactTextField {
        objectName: root.namePrefix + "TcpHost"
        fact: root.tcpHost
        enabled: root.editable
        shown: root._tcp
    }

    GPSFactTextField {
        objectName: root.namePrefix + "TcpPort"
        fact: root.tcpPort
        enabled: root.editable
        shown: root._tcp
        note: root.passive
              ? qsTr("Connect to a receiver or a serial-to-TCP bridge already running at the receiver's baud rate.")
              : qsTr("Connect to a receiver's TCP port or a serial-to-TCP bridge. A bridge must already run the receiver link at 115200 baud; QGroundControl cannot change a bridge's rate.")
    }

    GPSFactTextField {
        objectName: root.namePrefix + "UdpPort"
        fact: root.udpPort
        enabled: root.editable
        shown: root.receiver.effectiveConnectionType === RTKSettings.Udp

        GPSNoteLabel {
            objectName: root.namePrefix + "UdpExplanation"
            warning: !root.receiver.connectionSupported
            text: root.receiver.connectionSupported
                  ? root.udpPort.shortDescription
                  : qsTr("A configured base needs a serial, TCP or Bluetooth connection. UDP only receives data.")
        }
    }

    GPSNoteLabel {
        objectName: root.namePrefix + "BluetoothUnsupported"
        visible: root._bluetooth && !root.receiver.bluetoothSupported
        warning: true
        text: qsTr("Bluetooth serial receivers are not supported on this platform.")
    }

    GPSReceiverBluetoothDevice {
        Layout.minimumWidth: 0
        visible: root._bluetooth && root.receiver.bluetoothSupported
        namePrefix: root.namePrefix
        receiver: root.receiver
        addressFact: root.bluetoothAddress
        nameFact: root.bluetoothName
        editable: root.editable
        configured: !root.passive
    }

    GPSReceiverSerialPort {
        id: serialPort
        objectName: root.namePrefix + "SerialPort"
        Layout.minimumWidth: 0
        visible: root.receiver.serialSupported && root.receiver.effectiveConnectionType === RTKSettings.Serial
        deviceFact: root.serialDevice
        baudFact: root.serialBaudRate
        serialPorts: root.serialPorts
        serialBaudRates: root.serialBaudRates
        editable: root.editable
    }
}
