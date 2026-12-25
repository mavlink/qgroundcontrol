import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

/// Second step of the firmware page: which firmware to install on the board which is connected
ColumnLayout {
    id: control

    required property FirmwareUpgradeController controller

    readonly property bool localFile: _sourceIndex === 1

    /// The chosen firmware { url, label, version, buildType }, null if something is still missing
    readonly property var chosen: {
        if (localFile || !_build) {
            return null
        }
        return { url: _build.url, label: _buildLabel(_release, _build), version: _build.version, buildType: _release.buildType }
    }
    /// Why nothing is chosen
    readonly property string missingText: {
        if (chosen || localFile) {
            return ""
        }
        if (_release && _release.builds.length > 1) {
            return qsTr("Choose your board first.")
        }
        return _waitingForList ? qsTr("Waiting for the firmware list.") : qsTr("Choose a version first.")
    }

    // FirmwareUpgradeSettings.defaultFirmwareType
    readonly property int _firmwareTypePX4: 12
    readonly property int _firmwareTypeAPM: 3

    readonly property var   _settings:          QGroundControl.settingsManager.firmwareUpgradeSettings
    /// There is nothing to choose for the device
    readonly property bool  _failed:            controller.flashState === FirmwareUpgradeController.FlashState.Failed
    readonly property bool  _singleFirmware:    controller.singleFirmwareMode
    readonly property var   _stacks: {
        const stacks = []
        if (controller.px4Available) {
            stacks.push({ stack: FirmwareUpgradeController.AutoPilotStackPX4, type: _firmwareTypePX4, name: "PX4" })
        }
        if (controller.arduPilotAvailable) {
            stacks.push({ stack: FirmwareUpgradeController.AutoPilotStackAPM, type: _firmwareTypeAPM, name: "ArduPilot" })
        }
        return stacks
    }
    /// The stack which the user prefers, or the other one if only that has firmware for the board
    readonly property int   _stackIndex:        Math.max(_stacks.findIndex(stack => stack.type === _settings.defaultFirmwareType.rawValue), 0)
    readonly property var   _stack:             _stacks[_stackIndex] ?? null
    readonly property bool  _arduPilot:         !!_stack && _stack.stack === FirmwareUpgradeController.AutoPilotStackAPM
    readonly property bool  _waitingForList:    _arduPilot && controller.downloadingFirmwareList

    readonly property var   _release:           controller.releases.find(release => release.buildType === _buildType) ?? null
    readonly property int   _buildIndex: {
        if (!_release) {
            return -1
        }
        if (_boardVariant === null || _release.builds.length < 2) {
            return _release.bestBuild
        }
        const chosenIndex = _release.builds.findIndex(build => build.platform === _boardVariant)
        return chosenIndex >= 0 || _boardVariant === "" ? chosenIndex : _release.bestBuild
    }
    readonly property var   _build:             _release && _buildIndex >= 0 ? _release.builds[_buildIndex] : null

    readonly property bool  _wide:              width >= ScreenTools.defaultFontPixelWidth * 110
    /// Boards which share a board ID nearly always have the same version, so there is no need to wait for that choice
    readonly property var   _notesBuild:        _build ?? (_release ? _release.builds[0] : null) ?? null
    readonly property bool  _notesShown:        !_singleFirmware && !_waitingForList && !!_notesBuild
    readonly property string _notesVersion:     _notesBuild && _buildType !== FirmwareUpgradeController.DeveloperFirmware ? _notesBuild.version : ""
    readonly property var   _notes:             controller.releaseNotes[_notesVersion] ?? null
    readonly property bool  _hasNotes:          !!_notes && _notes.text !== ""
    readonly property string _noNotesText: {
        if (_buildType === FirmwareUpgradeController.DeveloperFirmware) {
            return qsTr("Development builds change every day and have no release notes.")
        }
        return controller.downloadingReleaseNotes ? qsTr("Downloading the release notes…") : qsTr("There are no release notes for this version, or they could not be downloaded. You can still install it.")
    }

    property int    _sourceIndex:   0
    property int    _buildType:     FirmwareUpgradeController.StableFirmware
    /// Platform of the build which the user chose from several for the same board ID. Empty: the user wants none of them.
    /// null: the user has not chosen, so it is the best match.
    property var    _boardVariant:  null

    spacing: ScreenTools.defaultFontPixelHeight * 0.5

    /// Back to the stable release, for another device
    function reset() {
        _sourceIndex = 0
        _buildType = FirmwareUpgradeController.StableFirmware
        _boardVariant = null
    }

    function buildTypeName(buildType) {
        switch (buildType) {
        case FirmwareUpgradeController.StableFirmware:
            return qsTr("Stable")
        case FirmwareUpgradeController.BetaFirmware:
            return qsTr("Beta")
        case FirmwareUpgradeController.DeveloperFirmware:
            return qsTr("Development")
        }
        return qsTr("Local file")
    }

    function _buildTypeText(buildType) {
        switch (buildType) {
        case FirmwareUpgradeController.StableFirmware:
            return _singleFirmware ? "" : qsTr("Tested release, for normal use.")
        case FirmwareUpgradeController.BetaFirmware:
            return qsTr("For beta testers only. It was flight tested, but its code is still changing.")
        }
        return qsTr("Latest code, for developers only. It was NOT flight tested.")
    }

    function _buildLabel(release, build) {
        if (_singleFirmware) {
            return qsTr("Standard version")
        }
        const name = _arduPilot && _settings.apmVehicleType.enumOrValueString ? "ArduPilot " + _settings.apmVehicleType.enumOrValueString : _stack ? _stack.name : ""
        return build.version !== "" ? name + " " + build.version : name + " " + buildTypeName(release.buildType)
    }

    Binding {
        target:     control.controller
        property:   "selectedStack"
        value:      control._stack ? control._stack.stack : FirmwareUpgradeController.AutoPilotStackPX4
    }

    QGCPalette { id: qgcPal }

    component Choice: ColumnLayout {
        property alias  caption:        choiceCaption.text
        property alias  model:          choiceBar.model
        property alias  currentIndex:   choiceBar.currentIndex
        property string barName

        signal activated(int index)

        spacing: ScreenTools.defaultFontPixelHeight * 0.25

        QGCCaptionLabel {
            id: choiceCaption
        }

        QGCRadioButtonBar {
            id:             choiceBar
            objectName:     parent.barName
            onActivated:    (index) => parent.activated(index)
        }
    }

    ConfigCallout {
        objectName: "firmware_chooseFailedCallout"
        visible:    control._failed
        kind:       ConfigCallout.Error
        icon:       "!"
        title:      qsTr("This device cannot be updated")
        text:       control.controller.errorString
    }

    ConfigRowsPanel {
        visible: !control._failed

        Flow {
            Layout.fillWidth:   true
            spacing:            ScreenTools.defaultFontPixelWidth * 3

            Choice {
                caption:        qsTr("Source")
                barName:        "firmware_sourceBar"
                model:          [ qsTr("Official release"), qsTr("Local file") ]
                currentIndex:   control._sourceIndex
                onActivated:    (index) => { control._sourceIndex = index }
            }

            Choice {
                caption:        qsTr("Flight stack")
                barName:        "firmware_stackBar"
                visible:        !control.localFile && !control._singleFirmware && control._stacks.length > 0
                model:          control._stacks.map(stack => stack.name)
                currentIndex:   control._stackIndex
                onActivated:    (index) => { control._settings.defaultFirmwareType.rawValue = control._stacks[index].type }
            }

            Choice {
                caption:        qsTr("Vehicle")
                barName:        "firmware_vehicleBar"
                visible:        !control.localFile && !control._singleFirmware && control._arduPilot
                model:          control._settings.apmVehicleType.enumStrings
                currentIndex:   control._settings.apmVehicleType.enumIndex
                onActivated:    (index) => { control._settings.apmVehicleType.enumIndex = index }
            }
        }
    }

    ConfigCallout {
        objectName: "firmware_localFileCallout"
        visible:    control.localFile && !control._failed
        title:      qsTr("Install a file from this computer")
        text:       qsTr("Choose a .px4, .apj or .bin file. It is checked against your board, and you can review it before anything is installed.")
    }

    ConfigCallout {
        objectName: "firmware_noFirmwareCallout"
        visible:    !control.localFile && !control._failed && !control._waitingForList && !control.controller.releases.some(release => release.builds.length > 0)
        title:      qsTr("No firmware found")
        text:       control._arduPilot ? qsTr("There is none for this board and vehicle, or the firmware list could not be downloaded. Choose another vehicle or a local file.") :
                                         qsTr("There is no official firmware for this board. You can still install a local file.")
    }

    GridLayout {
        Layout.fillWidth:   true
        visible:            !control.localFile && !control._failed
        columns:            control._wide ? 2 : 1
        columnSpacing:      control.spacing
        rowSpacing:         control.spacing

        ColumnLayout {
            id:                     versionColumn
            Layout.alignment:       Qt.AlignTop
            Layout.fillWidth:       true
            Layout.preferredWidth:  1
            spacing:                control.spacing

            ConfigRowsPanel {
                ConfigGroupHeader {
                    text: qsTr("Version")
                }

                QGCLabel {
                    objectName:         "firmware_waitingForList"
                    Layout.fillWidth:   true
                    color:              qgcPal.textSecondary
                    text:               qsTr("Downloading the list of firmware…")
                    visible:            control._waitingForList
                }

                Repeater {
                    model: control.controller.releases

                    ConfigSelectableCard {
                        id: releaseCard

                        required property var modelData

                        readonly property bool  _available: modelData.builds.length > 0
                        readonly property var   _shown:     _available ? modelData.builds[selected ? Math.max(control._buildIndex, 0) : Math.max(modelData.bestBuild, 0)] : null
                        readonly property bool  _stable:    modelData.buildType === FirmwareUpgradeController.StableFirmware

                        objectName:         "firmware_release_" + modelData.buildType
                        Layout.fillWidth:   true
                        implicitHeight:     releaseLayout.implicitHeight + ScreenTools.defaultFontPixelHeight
                        selected:           _available && modelData.buildType === control._buildType
                        enabled:            _available
                        opacity:            enabled ? 1 : 0.6
                        visible:            !control._waitingForList
                        onClicked:          control._buildType = modelData.buildType

                        RowLayout {
                            id:                 releaseLayout
                            anchors.fill:       parent
                            anchors.margins:    ScreenTools.defaultFontPixelHeight * 0.5
                            spacing:            ScreenTools.defaultFontPixelWidth

                            ColumnLayout {
                                Layout.fillWidth:   true
                                spacing:            0

                                QGCLabel {
                                    Layout.fillWidth:   true
                                    text:               releaseCard._shown ? control._buildLabel(releaseCard.modelData, releaseCard._shown) : qsTr("Not available for this board")
                                    font.bold:          true
                                    elide:              Text.ElideRight
                                }

                                ConfigNote {
                                    text: releaseCard._shown && releaseCard._shown.olderThanStable ?
                                              qsTr("There is no newer beta. This one is older than the stable release.") : control._buildTypeText(releaseCard.modelData.buildType)
                                }
                            }

                            QGCChip {
                                text:       control.buildTypeName(releaseCard.modelData.buildType)
                                textColor:  releaseCard._stable ? qgcPal.successText : qgcPal.warningText
                                visible:    !control._singleFirmware
                            }
                        }
                    }
                }
            }

            ConfigRowsPanel {
                visible: !!control._release && control._release.builds.length > 1

                ConfigGroupHeader {
                    text: qsTr("Board")
                }

                QGCLabel {
                    Layout.fillWidth:   true
                    wrapMode:           Text.WordWrap
                    color:              qgcPal.textSecondary
                    text:               qsTr("Several boards share board ID %1. Choose yours, the wrong firmware may not start.").arg(control.controller.boardId)
                }

                QGCComboBox {
                    objectName:             "firmware_boardCombo"
                    Layout.fillWidth:       true
                    Layout.maximumWidth:    ScreenTools.defaultFontPixelWidth * 50
                    model:                  [ qsTr("Choose your board") ].concat(control._release ? control._release.builds.map(build => build.name) : [])
                    currentIndex:           control._buildIndex + 1
                    // A new model goes back to the first entry
                    onModelChanged:         currentIndex = Qt.binding(() => control._buildIndex + 1)
                    onActivated:            (index) => { control._boardVariant = index > 0 ? control._release.builds[index - 1].platform : "" }
                }
            }
        }

        ConfigRowsPanel {
            objectName:             "firmware_releaseNotes"
            Layout.alignment:       Qt.AlignTop
            Layout.preferredWidth:  1
            Layout.preferredHeight: Math.max(control._wide ? versionColumn.implicitHeight : 0, ScreenTools.defaultFontPixelHeight * 20)
            visible:                control._notesShown

            RowLayout {
                Layout.fillWidth:   true
                spacing:            ScreenTools.defaultFontPixelWidth

                ConfigGroupHeader {
                    Layout.fillWidth:   true
                    text:               control._notesVersion !== "" ? qsTr("Release notes for %1").arg(control._notesVersion) : qsTr("Release notes")
                }

                QGCLabel {
                    objectName: "firmware_fullNotesLink"
                    text:       qsTr("Open in browser")
                    color:      qgcPal.accent
                    visible:    !!control._notes && control._notes.url !== ""

                    TapHandler {
                        onTapped: Qt.openUrlExternally(control._notes.url)
                    }
                }
            }

            QGCFlickable {
                id:                 notesFlickable
                Layout.fillWidth:   true
                Layout.fillHeight:  true
                contentWidth:       width
                contentHeight:      notesText.height

                QGCLabel {
                    id:                 notesText
                    objectName:         "firmware_releaseNotesText"
                    width:              notesFlickable.width - ScreenTools.defaultFontPixelWidth
                    wrapMode:           Text.Wrap
                    textFormat:         control._hasNotes && control._notes.richText ? Text.RichText : Text.PlainText
                    color:              control._hasNotes ? qgcPal.textPrimary : qgcPal.textSecondary
                    text: {
                        if (!control._hasNotes) {
                            return control._noNotesText
                        }
                        // Rich text does not use linkColor
                        return control._notes.richText ? control._notes.text.replace("<head>", "<head><style>a { color: " + qgcPal.accent + "; }</style>") : control._notes.text
                    }
                    onTextChanged:      notesFlickable.contentY = 0
                    onLinkActivated:    (link) => {
                        if (/^https?:/i.test(link)) {
                            Qt.openUrlExternally(link)
                        }
                    }
                }
            }
        }
    }
}
