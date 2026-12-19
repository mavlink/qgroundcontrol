import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

/// First step of the firmware page: which device to update, then how to get it into its bootloader
ColumnLayout {
    id: control

    required property FirmwareUpgradeController controller

    /// System location of the chosen port, empty if there is none
    property string selectedPort: ""
    /// What to call the chosen device
    readonly property string selectedName: {
        const port = controller.availablePorts.find(port => port.systemLocation === selectedPort)
        return port ? _portTitle(port) : ""
    }
    readonly property bool hasDevices: _devices.length > 0

    // QGCSerialPortInfo.BoardType_t
    readonly property int _boardTypePixhawk:    0
    readonly property int _boardTypeSiKRadio:   1

    readonly property var _devices:     controller.availablePorts.filter(port => _isDevice(port))
    readonly property var _otherPorts:  controller.availablePorts.filter(port => !_isDevice(port))

    readonly property bool _waiting:    controller.flashState === FirmwareUpgradeController.FlashState.WaitingForBootloader
    readonly property bool _failed:     controller.flashState === FirmwareUpgradeController.FlashState.Failed

    property bool _showOtherPorts:  false
    property bool _deviceGone:      false   ///< The device was unplugged to get it into its bootloader
    property bool _deviceSeen:      false   ///< The device was found since the user chose it

    spacing: ScreenTools.defaultFontPixelHeight * 0.5

    function _isDevice(port) {
        // The other ports of a device are with the other ports
        return port.primary && (port.boardType === _boardTypePixhawk || port.boardType === _boardTypeSiKRadio)
    }

    function _portTitle(port) {
        return port.boardName || port.description || port.portName
    }

    /// Keeps the selection while its port is there. A single device is selected by itself, several leave it to the user.
    function _updateSelection() {
        if (controller.flashActive || controller.availablePorts.some(port => port.systemLocation === selectedPort)) {
            return
        }
        selectedPort = _devices.length === 1 ? _devices[0].systemLocation : ""
    }

    Component.onCompleted: _updateSelection()

    on_WaitingChanged: {
        _deviceGone = false
        _deviceSeen = false
    }

    QGCPalette { id: qgcPal }

    Connections {
        target: control.controller

        function onAvailablePortsChanged() { control._updateSelection() }
        // The ports can have changed during the upgrade
        function onFlashStateChanged() { control._updateSelection() }
        function onBoardGone() { control._deviceGone = true }
        function onBoardFound() {
            control._deviceGone = false
            control._deviceSeen = true
        }
    }

    component PortCard: ConfigSelectableCard {
        id: card

        required property var modelData

        readonly property string _type: modelData.boardType === control._boardTypePixhawk ? qsTr("Flight controller") :
                                            modelData.boardType === control._boardTypeSiKRadio ? qsTr("Telemetry radio") : ""

        objectName:         "firmware_port_" + modelData.portName
        Layout.fillWidth:   true
        implicitHeight:     cardLayout.implicitHeight + ScreenTools.defaultFontPixelHeight
        selected:           modelData.systemLocation === control.selectedPort
        enabled:            !control._waiting
        onClicked:          control.selectedPort = modelData.systemLocation

        RowLayout {
            id:                 cardLayout
            anchors.fill:       parent
            anchors.margins:    ScreenTools.defaultFontPixelHeight * 0.5
            spacing:            ScreenTools.defaultFontPixelWidth

            ColumnLayout {
                Layout.fillWidth:   true
                spacing:            0

                QGCLabel {
                    Layout.fillWidth:   true
                    text:               control._portTitle(card.modelData)
                    font.bold:          true
                    elide:              Text.ElideRight
                }

                QGCLabel {
                    Layout.fillWidth:   true
                    text:               card.modelData.description ? card.modelData.portName + " - " + card.modelData.description : card.modelData.portName
                    visible:            card.modelData.portName !== control._portTitle(card.modelData)
                    font.family:        ScreenTools.fixedFontFamily
                    font.pointSize:     ScreenTools.smallFontPointSize
                    color:              qgcPal.textSecondary
                    elide:              Text.ElideRight
                }
            }

            QGCChip {
                text:       card._type
                textColor:  card.selected ? qgcPal.accent : qgcPal.textSecondary
                visible:    card._type !== ""
            }
        }
    }

    ConfigCallout {
        objectName: "firmware_connectCallout"
        visible:    control._waiting || control._failed || !control.hasDevices
        kind:       control._failed ? ConfigCallout.Error : control._waiting ? ConfigCallout.Active : ConfigCallout.Plain
        icon:       control._failed ? "!" : control._waiting ? "…" : ""
        title: {
            if (control._failed) {
                return qsTr("Could not connect to the device")
            }
            if (!control._waiting) {
                return qsTr("Plug in your device")
            }
            if (control._deviceGone || !control._deviceSeen) {
                return qsTr("Looking for the device")
            }
            return control.controller.replugRequired ? qsTr("Unplug the device, then plug it back in") : qsTr("Connecting to the bootloader")
        }
        text: {
            if (control._failed) {
                return control.controller.errorString + "\n" + qsTr("Unplug the device, plug it back in, then try again.")
            }
            if (!control._waiting) {
                return qsTr("Connect a flight controller or a SiK radio with a USB cable, directly to your computer and not through a hub.")
            }
            if (control._deviceGone) {
                return qsTr("Plug it back in. It is found by itself.")
            }
            if (control._deviceSeen && control.controller.replugRequired) {
                return qsTr("Firmware can only be changed right after the device starts. Make sure that no battery powers it.")
            }
            return qsTr("This can take a few seconds.")
        }
    }

    ConfigRowsPanel {
        visible: control.controller.availablePorts.length > 0

        ConfigGroupHeader {
            text: qsTr("Device")
        }

        QGCLabel {
            Layout.fillWidth:   true
            wrapMode:           Text.WordWrap
            color:              qgcPal.textSecondary
            text:               control._devices.length > 1 ? qsTr("Several devices are connected. Choose the one to update.") : qsTr("Choose the device to update.")
        }

        Repeater {
            model: control._devices

            PortCard { }
        }

        QGCLabel {
            objectName: "firmware_otherPortsToggle"
            text:       (control._showOtherPorts ? qsTr("Hide other ports") + " ▾" : qsTr("Show other ports") + " ▸")
            color:      qgcPal.accent
            visible:    control._otherPorts.length > 0

            TapHandler {
                onTapped: control._showOtherPorts = !control._showOtherPorts
            }
        }

        Repeater {
            model: control._showOtherPorts ? control._otherPorts : []

            PortCard { }
        }
    }
}
