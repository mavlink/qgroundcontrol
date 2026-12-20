import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

/// Firmware page: connect a device, choose its firmware, review that, then install it
SetupPage {
    id:             firmwarePage
    pageComponent:  firmwarePageComponent
    pageName:       qsTr("Firmware")
    showAdvanced:   !!globals.activeVehicle && _connecting

    property bool _connecting: true     ///< The page is at its first step

    Component {
        id: firmwarePageComponent

        ColumnLayout {
            id: page

            width:      availableWidth
            height:     availableHeight
            spacing:    _margins

            readonly property int _stepConnect: 0
            readonly property int _stepChoose:  1
            readonly property int _stepReview:  2
            readonly property int _stepInstall: 3

            readonly property int   _state:         firmwareController.flashState
            readonly property bool  _failed:        _state === FirmwareUpgradeController.FlashState.Failed
            readonly property bool  _complete:      _state === FirmwareUpgradeController.FlashState.Complete && !installStep.showingVerified
            readonly property bool  _ready:         _state === FirmwareUpgradeController.FlashState.FirmwareReady
            readonly property bool  _installing:    (firmwareController.flashActive && !firmwareController.cancellable) || installStep.showingVerified
            readonly property int   _step: {
                const state = _failed ? firmwareController.failedState : _state
                if (state <= FirmwareUpgradeController.FlashState.WaitingForBootloader) {
                    return _stepConnect
                }
                if (state === FirmwareUpgradeController.FlashState.SelectingFirmware) {
                    return _stepChoose
                }
                return state <= FirmwareUpgradeController.FlashState.FirmwareReady ? _stepReview : _stepInstall
            }

            property string _deviceName
            /// What the user chose { label, version, buildType }, as the choice can change while the page shows it
            property var    _firmware:      ({ label: "", version: "", buildType: FirmwareUpgradeController.StableFirmware })
            property string _installLabel   ///< What is being installed. The controller forgets the file after the end.
            property string _log
            property QtObject _autoDisconnectLinkManager    ///< Link manager of the vehicle which _connect() set to disconnect by itself

            function setupPageCompleted() {
                firmwareController.startBoardSearch()
            }

            function _appendLog(text) {
                _log = _log === "" ? text : _log + "\n" + text
            }

            function _connect() {
                _deviceName = connectStep.selectedName
                // The vehicle goes away when the device starts its bootloader
                const vehicle = QGroundControl.multiVehicleManager.activeVehicle
                if (vehicle && !vehicle.vehicleLinkManager.autoDisconnect) {
                    _autoDisconnectLinkManager = vehicle.vehicleLinkManager
                    _autoDisconnectLinkManager.autoDisconnect = true
                }
                _appendLog(qsTr("Connecting to %1").arg(_deviceName))
                firmwareController.flashPort(connectStep.selectedPort)
            }

            /// The vehicle is still there if the update was cancelled, or if it is not the device which was updated
            function _restoreAutoDisconnect() {
                if (_autoDisconnectLinkManager) {
                    _autoDisconnectLinkManager.autoDisconnect = false
                    _autoDisconnectLinkManager = null
                }
            }

            function _review(source, label, version, buildType) {
                _firmware = { label: label, version: version, buildType: buildType }
                firmwareController.prepareFirmware(source)
            }

            function _install() {
                _installLabel = reviewStep.installLabel
                firmwareController.flashPreparedFirmware()
            }

            function _startOver() {
                firmwareController.cancel()
                chooseStep.reset()
            }

            /// Why the user can't leave the page: the device would stay in its bootloader
            readonly property string _blockedReason: _installing ? qsTr("Wait for the firmware installation to end") :
                                                        firmwareController.cancellable || (_failed && firmwareController.boardConnected) ?
                                                            qsTr("Complete or cancel the firmware update first") : ""

            on_StepChanged:             pageFlickable.contentY = 0
            on_BlockedReasonChanged:    globals.navigationBlockedReason = _blockedReason
            Component.onDestruction: {
                globals.navigationBlockedReason = ""
                _restoreAutoDisconnect()
            }

            Binding {
                target:     firmwarePage
                property:   "_connecting"
                value:      page._step === page._stepConnect
            }

            FirmwareUpgradeController {
                id:         firmwareController
                objectName: "firmware_controller"

                onFlashStateChanged: {
                    if (!flashActive) {
                        page._restoreAutoDisconnect()
                    }
                }

                onBoardGone: {
                    if (flashActive) {
                        page._appendLog(qsTr("Device disconnected, waiting for its bootloader"))
                    }
                }

                onBoardFound: {
                    if (flashActive) {
                        page._appendLog(qsTr("Found %1 on %2").arg(boardType).arg(boardPort))
                        page._deviceName = boardType
                        if (sikRadio) {
                            page._firmware = { label: qsTr("SiK radio firmware"), version: "", buildType: FirmwareUpgradeController.StableFirmware }
                        }
                    }
                }

                onError:            log.open = true
                onStatusMessage:    (text) => page._appendLog(text)
            }

            QGCFileDialog {
                id:             fileDialog
                title:          qsTr("Select Firmware File")
                nameFilters:    [ qsTr("Firmware Files") + " (*.px4 *.apj *.bin)", fileDialog.allFilesFilter ]
                folder:         QGroundControl.settingsManager.appSettings.logSavePath

                onAcceptedForLoad: (file) => {
                    close()
                    page._review(file, file.split(/[\\/]/).pop(), "", FirmwareUpgradeController.CustomFirmware)
                }
            }

            ConfigRowsPanel {
                ConfigSegmentBar {
                    objectName: "firmware_steps"
                    labels:     [ qsTr("Connect"), qsTr("Choose"), qsTr("Review"), qsTr("Install") ]
                    states:     labels.map((label, index) => {
                        if (index < page._step || page._complete) {
                            return ConfigSegmentBar.Done
                        }
                        if (index > page._step) {
                            return ConfigSegmentBar.Pending
                        }
                        return page._failed ? ConfigSegmentBar.Failed : ConfigSegmentBar.Active
                    })
                }
            }

            QGCFlickable {
                id:                 pageFlickable
                objectName:         "firmware_flickable"
                Layout.fillWidth:   true
                Layout.fillHeight:  true
                contentWidth:       width
                contentHeight:      contentColumn.implicitHeight
                clip:               true

                ColumnLayout {
                    id:         contentColumn
                    width:      pageFlickable.width
                    spacing:    _margins

                    FirmwareConnectStep {
                        id:                 connectStep
                        Layout.fillWidth:   true
                        controller:         firmwareController
                        visible:            page._step === page._stepConnect
                    }

                    FirmwareChooseStep {
                        id:                 chooseStep
                        Layout.fillWidth:   true
                        controller:         firmwareController
                        visible:            page._step === page._stepChoose
                    }

                    FirmwareReviewStep {
                        id:                         reviewStep
                        Layout.fillWidth:           true
                        controller:                 firmwareController
                        deviceName:                 page._deviceName
                        firmwareLabel:              page._firmware.label
                        firmwareVersion:            page._firmware.version
                        buildType:                  page._firmware.buildType
                        buildTypeName:              chooseStep.buildTypeName(page._firmware.buildType)
                        visible:                    page._step === page._stepReview
                        onChangeDeviceRequested:    page._startOver()
                        onChangeFirmwareRequested:  firmwareController.chooseFirmware()
                    }

                    FirmwareInstallStep {
                        id:                 installStep
                        Layout.fillWidth:   true
                        controller:         firmwareController
                        firmwareLabel:      page._installLabel
                        visible:            page._step === page._stepInstall
                    }

                    // These act on the connected vehicle over MAVLink, not on the device chosen above
                    ConfigRowsPanel {
                        visible: firmwarePage.advanced && page._step === page._stepConnect

                        ConfigGroupHeader {
                            text: qsTr("Connected vehicle")
                        }

                        QGCLabel {
                            Layout.fillWidth:   true
                            wrapMode:           Text.WordWrap
                            color:              qgcPal.textSecondary
                            text:               globals.activeVehicle ?
                                                    qsTr("These act on vehicle %1 (%2, link %3), not on the device chosen above.")
                                                        .arg(globals.activeVehicle.id)
                                                        .arg(globals.activeVehicle.firmwareTypeString)
                                                        .arg(globals.activeVehicle.vehicleLinkManager.primaryLinkName) :
                                                    qsTr("No vehicle is connected.")
                        }

                        Flow {
                            Layout.fillWidth:   true
                            spacing:            ScreenTools.defaultFontPixelWidth

                            QGCButton {
                                objectName: "firmware_flashBootloaderButton"
                                text:       qsTr("Flash ChibiOS Bootloader")
                                visible:    !!globals.activeVehicle && globals.activeVehicle.apmFirmware
                                onClicked:  globals.activeVehicle.flashBootloader()
                            }

                            QGCButton {
                                objectName: "firmware_rebootToRomBootloaderButton"
                                text:       qsTr("Reboot to ROM Bootloader")
                                enabled:    !!globals.activeVehicle && !globals.activeVehicle.armed
                                onClicked: {
                                    // The vehicle can disconnect, or another become active, while the dialog is open
                                    const vehicle = globals.activeVehicle
                                    QGroundControl.showMessageDialog(firmwarePage, qsTr("Reboot to ROM Bootloader"),
                                                                     qsTr("The vehicle will reboot into its processor's ROM bootloader (such as STM32 USB DFU), so that vendor tools can rewrite all of its flash.\n\nIt will stay in the ROM bootloader, with no MAVLink connection, until it is power cycled.\n\nSelect Ok to continue."),
                                                                     Dialog.Cancel | Dialog.Ok,
                                                                     function() {
                                                                         if (vehicle && vehicle === globals.activeVehicle) {
                                                                             vehicle.rebootVehicleToRomBootloader()
                                                                         }
                                                                     })
                                }
                            }
                        }
                    }

                    ConfigRowsPanel {
                        visible: page._log !== ""

                        ConfigLog {
                            id:         log
                            objectName: "firmware_log"
                            log:        page._log

                            QGCButton {
                                text:       qsTr("Copy")
                                onClicked:  QGroundControl.copyToClipboard(page._log)
                            }
                        }
                    }
                }
            }

            // The actions stay in the same place in every step
            ConfigRowsPanel {
                RowLayout {
                    id:                 actionBar
                    Layout.fillWidth:   true
                    spacing:            ScreenTools.defaultFontPixelWidth

                    readonly property bool _wrongFile:      page._failed && firmwareController.failedState === FirmwareUpgradeController.FlashState.CheckingFirmware
                    /// The board is still there after a failure, so the user can try again without it being plugged in again
                    readonly property bool _canRetry:       page._failed && firmwareController.boardConnected

                    readonly property string _primaryText: {
                        switch (page._step) {
                        case page._stepConnect:
                            return page._failed ? qsTr("Try again") : qsTr("Continue")
                        case page._stepChoose:
                            return page._failed ? qsTr("Start over") : chooseStep.localFile ? qsTr("Choose file") : qsTr("Continue")
                        case page._stepReview:
                            if (_wrongFile && !firmwareController.sikRadio) {
                                return qsTr("Choose other firmware")
                            }
                            return page._failed ? qsTr("Try again") : qsTr("Install")
                        }
                        return page._failed ? qsTr("Try again") : qsTr("Done")
                    }
                    readonly property bool _primaryEnabled: {
                        switch (page._step) {
                        case page._stepConnect:
                            return !firmwareController.flashActive && connectStep.selectedPort !== ""
                        case page._stepChoose:
                            return page._failed || chooseStep.localFile || chooseStep.chosen !== null
                        case page._stepReview:
                            return _canRetry || (page._ready && reviewStep.confirmed)
                        }
                        return true
                    }
                    /// Why the primary button cannot be used
                    readonly property string _reason: {
                        if (page._installing) {
                            return qsTr("The installation cannot be cancelled.")
                        }
                        if (_primaryEnabled) {
                            return ""
                        }
                        switch (page._step) {
                        case page._stepConnect:
                            return firmwareController.flashActive ? qsTr("Waiting for the device.") : connectStep.hasDevices ? qsTr("Choose a device first.") : qsTr("No device found.")
                        case page._stepChoose:
                            return chooseStep.missingText
                        }
                        return page._ready ? qsTr("Confirm the build above first.") : qsTr("Waiting for the firmware.")
                    }

                    function _primaryClicked() {
                        switch (page._step) {
                        case page._stepConnect:
                            page._connect()
                            break
                        case page._stepChoose:
                            if (page._failed) {
                                page._startOver()
                            } else if (chooseStep.localFile) {
                                fileDialog.openForLoad()
                            } else {
                                page._review(chooseStep.chosen.url, chooseStep.chosen.label, chooseStep.chosen.version, chooseStep.chosen.buildType)
                            }
                            break
                        case page._stepReview:
                            if (page._ready) {
                                page._install()
                            } else if (_wrongFile && !firmwareController.sikRadio) {
                                firmwareController.chooseFirmware()
                            } else {
                                firmwareController.prepareFirmware(firmwareController.firmwareSource)
                            }
                            break
                        default:
                            if (page._failed) {
                                // The device has to be plugged in again, but the choice of firmware stays
                                firmwareController.cancel()
                            } else {
                                page._startOver()
                            }
                            break
                        }
                    }

                    QGCButton {
                        objectName: "firmware_cancelButton"
                        text:       qsTr("Cancel")
                        visible:    firmwareController.cancellable || actionBar._canRetry
                        onClicked: {
                            page._appendLog(qsTr("Cancelled"))
                            page._startOver()
                        }
                    }

                    QGCLabel {
                        objectName:             "firmware_reason"
                        Layout.fillWidth:       true
                        horizontalAlignment:    Text.AlignRight
                        wrapMode:               Text.WordWrap
                        color:                  qgcPal.textSecondary
                        text:                   actionBar._reason
                    }

                    QGCButton {
                        objectName: "firmware_backButton"
                        text:       qsTr("Back")
                        visible:    page._step === page._stepReview && !firmwareController.sikRadio
                        onClicked:  firmwareController.chooseFirmware()
                    }

                    QGCButton {
                        objectName: "firmware_primaryButton"
                        text:       actionBar._primaryText
                        primary:    true
                        visible:    !page._installing
                        enabled:    actionBar._primaryEnabled
                        onClicked:  actionBar._primaryClicked()
                    }
                }
            }
        }
    }
}
