import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

/// Third step of the firmware page: what will be installed on which device, after the firmware was downloaded and checked
ColumnLayout {
    id: control

    required property FirmwareUpgradeController controller

    required property string    deviceName
    /// What the user chose, such as "PX4 v1.18.0"
    required property string    firmwareLabel
    /// The version which the user chose, empty if it is not known
    required property string    firmwareVersion
    required property string    buildTypeName
    required property int       buildType

    /// What is going to be installed, with the version which the firmware file states
    readonly property string installLabel: {
        const version = controller.preparedFirmwareVersion
        return version !== "" && version.replace(/^v/i, "") !== firmwareVersion.replace(/^v/i, "") ? qsTr("%1 (file is %2)").arg(firmwareLabel).arg(version) : firmwareLabel
    }
    /// The user has confirmed what has to be confirmed
    readonly property bool confirmed: !_development || confirmCheckBox.checked

    signal changeDeviceRequested
    signal changeFirmwareRequested

    readonly property bool _ready:          controller.flashState === FirmwareUpgradeController.FlashState.FirmwareReady
    readonly property bool _failed:         controller.flashState === FirmwareUpgradeController.FlashState.Failed
    readonly property bool _development:    buildType === FirmwareUpgradeController.DeveloperFirmware
    readonly property bool _beta:           buildType === FirmwareUpgradeController.BetaFirmware
    readonly property bool _remote:         /^https?:/i.test(controller.firmwareSource)
    // A .bin file is only the image
    readonly property bool _unchecked:      /\.bin$/i.test(controller.firmwareSource)

    property bool _helpOpen: false

    spacing: ScreenTools.defaultFontPixelHeight * 0.5

    on_ReadyChanged: confirmCheckBox.checked = false

    QGCPalette { id: qgcPal }

    component ReviewRow: RowLayout {
        property alias  caption:    captionLabel.text
        property alias  value:      valueLabel.text
        property alias  detail:     detailLabel.text
        property alias  chip:       chipItem.text
        property alias  chipColor:  chipItem.textColor
        property string changeName: ""  ///< objectName of the change button, which is hidden without it

        signal changeRequested

        Layout.fillWidth:   true
        spacing:            ScreenTools.defaultFontPixelWidth * 2

        QGCCaptionLabel {
            id:                     captionLabel
            Layout.preferredWidth:  ScreenTools.defaultFontPixelWidth * 12
            Layout.alignment:       Qt.AlignTop
            Layout.topMargin:       ScreenTools.defaultFontPixelHeight * 0.15
        }

        ColumnLayout {
            Layout.fillWidth:   true
            spacing:            0

            RowLayout {
                spacing: ScreenTools.defaultFontPixelWidth

                QGCLabel {
                    id:                 valueLabel
                    Layout.fillWidth:   true
                    font.bold:          true
                    wrapMode:           Text.WrapAtWordBoundaryOrAnywhere
                }

                QGCChip {
                    id:         chipItem
                    visible:    text !== ""
                }
            }

            QGCLabel {
                id:                 detailLabel
                Layout.fillWidth:   true
                font.family:        ScreenTools.fixedFontFamily
                font.pointSize:     ScreenTools.smallFontPointSize
                color:              qgcPal.textSecondary
                wrapMode:           Text.WrapAtWordBoundaryOrAnywhere
                visible:            text !== ""
            }
        }

        QGCButton {
            objectName: parent.changeName
            text:       qsTr("Change")
            visible:    parent.changeName !== ""
            onClicked:  parent.changeRequested()
        }
    }

    component Separator: Rectangle {
        Layout.fillWidth:   true
        implicitHeight:     1
        color:              qgcPal.borderSubtle
    }

    ConfigCallout {
        objectName: "firmware_reviewCallout"
        kind:       control._failed ? ConfigCallout.Error : control._ready ? ConfigCallout.Plain : ConfigCallout.Active
        icon:       control._failed ? "!" : control._ready ? "" : "…"
        title: {
            if (control._failed) {
                return control.controller.failedState === FirmwareUpgradeController.FlashState.CheckingFirmware ?
                            qsTr("This firmware cannot be installed") : qsTr("Download failed")
            }
            if (control._ready) {
                return qsTr("Ready to install")
            }
            return control.controller.flashState === FirmwareUpgradeController.FlashState.CheckingFirmware ? qsTr("Checking the firmware") : qsTr("Downloading the firmware")
        }
        text: {
            if (control._failed) {
                return control.controller.errorString + "\n" + qsTr("Nothing on the device was changed.")
            }
            return control._ready ? qsTr("Installing replaces the firmware on the device. Check that everything below is right.") : qsTr("Nothing on the device is changed yet.")
        }
    }

    ProgressBar {
        objectName:         "firmware_downloadProgress"
        Layout.fillWidth:   true
        value:              control.controller.progress
        visible:            control.controller.flashState === FirmwareUpgradeController.FlashState.Downloading
        // The fill and the track in the Basic style, whose own colors look reversed on a dark background
        palette.dark:       qgcPal.accent
        palette.midlight:   qgcPal.borderSubtle
    }

    ConfigRowsPanel {
        ReviewRow {
            caption:            qsTr("Device")
            value:              control.deviceName
            detail:             qsTr("Board ID %1, %2").arg(control.controller.boardId).arg(control.controller.boardPort)
            changeName:         "firmware_changeDevice"
            onChangeRequested:  control.changeDeviceRequested()
        }

        Separator { }

        ReviewRow {
            objectName:         "firmware_reviewFirmware"
            caption:            qsTr("Firmware")
            value:              control.installLabel
            detail:             control.controller.preparedFirmwareIdentity !== "" ? qsTr("Build %1").arg(control.controller.preparedFirmwareIdentity) : ""
            chip:               control.buildTypeName
            chipColor:          control.buildType === FirmwareUpgradeController.StableFirmware ? qgcPal.successText : qgcPal.warningText
            changeName:         control.controller.sikRadio ? "" : "firmware_changeFirmware"
            onChangeRequested:  control.changeFirmwareRequested()
        }

        Separator { }

        ReviewRow {
            caption:    qsTr("Source")
            value:      control._remote ? control.controller.firmwareSource.split("/")[2] : qsTr("This computer")
            detail:     control.controller.firmwareSource
        }

        Separator { visible: control._ready }

        ReviewRow {
            caption:    qsTr("Size")
            value:      qsTr("%1 KB, fits this board").arg(Math.round(control.controller.preparedFirmwareSize / 1024).toLocaleString(Qt.locale(), "f", 0))
            visible:    control._ready
        }
    }

    ConfigCallout {
        objectName: "firmware_uncheckedCallout"
        visible:    control._ready && control._unchecked
        kind:       ConfigCallout.Error
        icon:       "!"
        title:      qsTr("The board cannot be checked")
        text:       qsTr("A .bin file does not say which board it is for. Make sure that it is the right one.")
    }

    ConfigCallout {
        objectName: "firmware_testBuildCallout"
        visible:    control._development || control._beta
        kind:       ConfigCallout.Error
        icon:       "!"
        title:      control._development ? qsTr("Not flight tested") : qsTr("Beta firmware")
        text:       control._development ? qsTr("This build is only for developers. Run bench tests without props first, and do NOT fly it without additional safety precautions.") :
                                           qsTr("This version is only for beta testers. Do NOT use it for normal operation.")
    }

    QGCCheckBox {
        id:         confirmCheckBox
        objectName: "firmware_confirmCheckBox"
        text:       qsTr("I understand that this build was not flight tested")
        visible:    control._development && control._ready
    }

    ConfigRowsPanel {
        QGCLabel {
            Layout.fillWidth:   true
            wrapMode:           Text.WordWrap
            text:               qsTr("Power the device from USB only, with no battery, and connect it directly to your computer and not through a hub.")
        }

        QGCLabel {
            objectName: "firmware_helpToggle"
            text:       qsTr("If something goes wrong") + (control._helpOpen ? " ▾" : " ▸")
            color:      qgcPal.accent

            TapHandler {
                onTapped: control._helpOpen = !control._helpOpen
            }
        }

        QGCLabel {
            Layout.fillWidth:   true
            wrapMode:           Text.WordWrap
            color:              qgcPal.textSecondary
            text:               qsTr("The part of the device which installs firmware is not replaced. If the installation is interrupted, unplug the device, plug it back in, and install the firmware again.")
            visible:            control._helpOpen
        }
    }
}
