pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The Bluetooth device of the GNSS receiver: the saved device, and the devices a scan finds to choose from.
ColumnLayout {
    id: root

    required property string namePrefix
    required property GPSReceiver receiver
    required property Fact addressFact
    required property Fact nameFact
    // Keep discovery available while hiding the picker so it can cancel its own scan.
    property var discovery: null
    property bool editable: true
    property bool configured: true

    readonly property string _address: String(addressFact.rawValue).trim()
    readonly property string _name: String(nameFact.rawValue)
    readonly property bool _scanning: discovery ? discovery.scanning : false
    readonly property var _found: {
        const found = []
        const listed = root.discovery ? root.discovery.devicesModel : []
        for (let i = 0; i < listed.length; ++i) {
            const address = String(listed[i].address || "").trim()
            if (root.receiver.validBluetoothAddress(address))
                found.push({ address: address, name: String(listed[i].name || "") })
        }
        found.sort((a, b) => a.name.localeCompare(b.name) || a.address.localeCompare(b.address))
        return found
    }
    /// The saved device comes first, whether or not a scan lists it: it may be off or out of range now. Without one,
    /// an entry that selects nothing takes its place.
    readonly property var _choices: [{ address: root._address, name: root._name },
                                     ...root._found.filter(device => device.address.toUpperCase() !== root._address.toUpperCase())]
    property var _devices: []
    property string _scanError
    /// This picker started the scan that runs, or asked for one that has not started yet.
    property bool _ownsScan: false

    spacing: ScreenTools.defaultFontPixelHeight / 4

    function _label(device) {
        if (device.address === "")
            return qsTr("Select a device")
        // Device names come from the radio. Keep the combo box from interpreting them as rich text.
        const name = device.name.replace(/</g, "‹")
        // Substitute the radio name last so percent placeholders in it remain literal.
        //: %1 is the Bluetooth address and %2 the device name
        return name !== "" ? qsTr("%2 – %1").arg(device.address).arg(name) : device.address
    }

    function _stopScan() {
        if (root._scanning)
            root.discovery.stopScan()
    }

    // Hiding or locking one picker must leave a scan started by the other running.
    function _stopOwnScan() {
        if (root._ownsScan)
            root._stopScan()
    }

    GPSField {
        label: qsTr("Bluetooth device")

        QGCComboBox {
            id: picker
            objectName: root.namePrefix + "BluetoothDevice"
            labelElide: Text.ElideMiddle
            popupElide: Text.ElideMiddle
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            enabled: root.editable && root._devices.length > 1
            model: root._devices.map(device => root._label(device))
            currentIndex: 0
            onActivated: index => {
                if (index <= 0 || index >= root._devices.length)
                    return
                const address = root._devices[index].address.toUpperCase()
                // A later report may have ruled out Classic support for this address.
                const device = root._found.find(entry => entry.address.toUpperCase() === address)
                currentIndex = 0
                if (!device)
                    return
                root._stopScan()
                // The name first: the address is what selects another connection.
                root.nameFact.rawValue = device.name
                root.addressFact.rawValue = device.address
            }
        }

        QGCButton {
            objectName: root.namePrefix + "BluetoothScan"
            text: root._scanning ? qsTr("Stop Scan") : qsTr("Scan for Devices")
            enabled: root.editable && root.discovery !== null
            onClicked: {
                if (root._scanning) {
                    root.discovery.stopScan()
                } else {
                    root._scanError = ""
                    root._ownsScan = true
                    root.discovery.startScan()
                }
            }
        }

        QGCButton {
            objectName: root.namePrefix + "BluetoothForget"
            visible: root.editable && root._address !== ""
            text: qsTr("Forget Bluetooth device")
            onClicked: {
                root.addressFact.rawValue = ""
                root.nameFact.rawValue = ""
            }
        }

        GPSNoteLabel {
            objectName: root.namePrefix + "BluetoothScanError"
            visible: text !== ""
            warning: true
            text: root._scanError
        }

        GPSNoteLabel {
            objectName: root.namePrefix + "BluetoothScanResult"
            visible: !!root.discovery && root.discovery.scanCompleted && root._choices.length === 1 && root._scanError === ""
            text: root._found.length === 0 ? qsTr("No Bluetooth Classic devices found.") : qsTr("Only the saved Bluetooth device was found.")
        }

        GPSNoteLabel {
            objectName: root.namePrefix + "BluetoothNote"
            text: root._scanning
                  ? qsTr("Scanning for Bluetooth devices...")
                  : root._address === ""
                    ? qsTr("Pair the Bluetooth Classic receiver in your system settings, then scan and select it. Bluetooth Low Energy is unsupported.")
                    : root.configured
                      ? qsTr("A Bluetooth Serial Port Profile adapter must already run the receiver link at 115200 baud.")
                      : qsTr("Set the Bluetooth Serial Port Profile adapter to the receiver's baud rate.")
        }
    }

    // New discoveries can sort ahead of the highlighted device. Keep the displayed list until the popup closes.
    Binding {
        target: root
        property: "_devices"
        value: root._choices
        when: !picker.popup.visible
        restoreMode: Binding.RestoreNone
    }

    Connections {
        target: root.discovery
        function onErrorOccurred(error) {
            root._scanError = error
            root._ownsScan = false
        }
        function onScanningChanged() {
            // The _scanning binding may still have its previous value.
            if (root.discovery.scanning)
                root._scanError = ""
            else
                root._ownsScan = false
        }
    }

    onEditableChanged: {
        if (!editable)
            _stopOwnScan()
    }
    function _updateDiscovery() {
        if (visible)
            discovery = receiver.bluetoothDiscovery()
        else
            _stopOwnScan()
    }

    onVisibleChanged: _updateDiscovery()
    Component.onCompleted: _updateDiscovery()
    Component.onDestruction: _stopOwnScan()
}
