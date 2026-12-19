import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

/// Last step of the firmware page: how far the installation is, and how it ended
ColumnLayout {
    id: control

    required property FirmwareUpgradeController controller

    /// What is installed, such as "PX4 v1.18.0"
    required property string firmwareLabel

    /// The step still shows that the firmware was verified, although the installation has moved on
    readonly property bool  showingVerified: verifiedTimer.running

    readonly property int   _state:     showingVerified ? FirmwareUpgradeController.FlashState.Verifying : controller.flashState
    readonly property bool  _failed:    _state === FirmwareUpgradeController.FlashState.Failed
    readonly property bool  _complete:  _state === FirmwareUpgradeController.FlashState.Complete
    /// The state which the installation is in, or failed in
    readonly property int   _stage:     _failed ? controller.failedState : _state
    readonly property bool  _untouched: _stage === FirmwareUpgradeController.FlashState.StartingFlash

    spacing: ScreenTools.defaultFontPixelHeight * 0.5

    QGCPalette { id: qgcPal }

    // Most boards verify with a single checksum, which has no progress to show and is done at once. Without a pause the
    // user would not see it happen.
    Timer {
        id:         verifiedTimer
        interval:   750
    }

    Connections {
        target: control.controller

        property bool _verifying: false

        function onFlashStateChanged() {
            const state = control.controller.flashState
            const verified = _verifying && (state === FirmwareUpgradeController.FlashState.Rebooting || state === FirmwareUpgradeController.FlashState.Complete)
            _verifying = state === FirmwareUpgradeController.FlashState.Verifying
            if (verified && control.controller.progress === 0) {
                verifiedTimer.restart()
            } else if (!control.controller.flashActive && state !== FirmwareUpgradeController.FlashState.Complete) {
                verifiedTimer.stop()
            }
        }
    }

    component StageRow: Rectangle {
        id: row

        /// The FlashState which the row shows
        required property int       stage
        required property string    name

        // The flash starts with erasing
        readonly property bool _current:    control._stage === stage ||
                                                (control._untouched && stage === FirmwareUpgradeController.FlashState.Erasing)
        readonly property bool _done:       control._stage > stage
        readonly property bool _active:     _current && !control._failed
        readonly property bool _rowFailed:  _current && control._failed

        Layout.fillWidth:   true
        implicitHeight:     rowLayout.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.6
        radius:             ScreenTools.defaultBorderRadius
        color:              _active ? qgcPal.accentSubtle : qgcPal.windowCard
        border.color:       _done ? qgcPal.colorGreen : _rowFailed ? qgcPal.colorRed : _active ? qgcPal.accent : qgcPal.borderSubtle

        RowLayout {
            id:                 rowLayout
            anchors.fill:       parent
            anchors.margins:    ScreenTools.defaultFontPixelWidth
            spacing:            ScreenTools.defaultFontPixelWidth

            QGCLabel {
                Layout.preferredWidth:  ScreenTools.defaultFontPixelWidth * 14
                text:                   row.name
                font.bold:              true
            }

            ProgressBar {
                objectName:         "firmware_installProgress"
                Layout.fillWidth:   true
                value:              control.showingVerified ? 1 : control.controller.progress
                visible:            row._active && control._state >= FirmwareUpgradeController.FlashState.Erasing &&
                                        row.stage !== FirmwareUpgradeController.FlashState.Rebooting &&
                                        (row.stage !== FirmwareUpgradeController.FlashState.Verifying || control.controller.progress > 0 || control.showingVerified)
                // The fill and the track in the Basic style, whose own colors look reversed on a dark background
                palette.dark:       control.showingVerified ? qgcPal.colorGreen : qgcPal.accent
                palette.midlight:   qgcPal.borderSubtle
            }

            Item { Layout.fillWidth: true }

            QGCLabel {
                text:           row._done ? "✓ " + qsTr("Done") : row._rowFailed ? "! " + qsTr("Failed") :
                                    !row._active ? qsTr("Waiting") : control.showingVerified ? "✓ " + qsTr("Verified") : qsTr("In progress")
                font.pointSize: ScreenTools.smallFontPointSize
                font.bold:      row._done || row._current
                color:          row._done || (row._active && control.showingVerified) ? qgcPal.successText : row._rowFailed ? qgcPal.errorText : row._active ? qgcPal.accent : qgcPal.textSecondary
            }
        }
    }

    ConfigCallout {
        objectName: "firmware_installCallout"
        kind:       control._failed ? ConfigCallout.Error : control._complete ? ConfigCallout.Success : ConfigCallout.Active
        icon:       control._failed ? "!" : control._complete ? "✓" : "…"
        title:      control._failed ? qsTr("Installation failed") :
                        control._complete ? qsTr("%1 is installed").arg(control.firmwareLabel) : qsTr("Installing %1").arg(control.firmwareLabel)
        text: {
            if (control._failed) {
                return control.controller.errorString + "\n" +
                        (control._untouched ? qsTr("The old firmware was not changed.") :
                         control._stage === FirmwareUpgradeController.FlashState.Erasing ?
                                              qsTr("The old firmware may have been erased. If so, the device does not work until firmware is installed. Unplug it, plug it back in, then try again. Connect it directly to your computer and not through a hub.") :
                                              qsTr("The old firmware was erased, so the device does not work until firmware is installed. Unplug it, plug it back in, then try again. Connect it directly to your computer and not through a hub."))
            }
            if (control._complete) {
                return control.controller.sikRadio ? qsTr("The radio restarts by itself.") :
                                                     qsTr("The device restarts and connects by itself. Check the Summary page for anything which has to be set up, such as the airframe and the sensors.")
            }
            return qsTr("Do not unplug the device.")
        }
    }

    ConfigRowsPanel {
        ConfigGroupHeader {
            text: qsTr("Progress")
        }

        StageRow { stage: FirmwareUpgradeController.FlashState.Downloading;        name: qsTr("Download") }
        StageRow { stage: FirmwareUpgradeController.FlashState.CheckingFirmware;   name: qsTr("Check file") }
        StageRow { stage: FirmwareUpgradeController.FlashState.Erasing;            name: qsTr("Erase") }
        StageRow { stage: FirmwareUpgradeController.FlashState.Programming;        name: qsTr("Write") }
        StageRow { stage: FirmwareUpgradeController.FlashState.Verifying;          name: qsTr("Verify") }
        StageRow { stage: FirmwareUpgradeController.FlashState.Rebooting;          name: qsTr("Restart") }
    }
}
