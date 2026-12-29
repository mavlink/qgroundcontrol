import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

RowLayout {
    id:         control
    spacing:    ScreenTools.defaultFontPixelWidth

    property var    _activeVehicle:     QGroundControl.multiVehicleManager.activeVehicle
    property var    _guidedController:  globals.guidedControllerFlyView
    property bool   _armed:             _activeVehicle ? _activeVehicle.armed : false
    property real   _margins:           ScreenTools.defaultFontPixelWidth
    property real   _spacing:           ScreenTools.defaultFontPixelWidth / 2
    property bool   _healthAndArmingChecksSupported: _activeVehicle ? _activeVehicle.healthAndArmingCheckReport.supported : false
    property var    _readiness:         _activeVehicle ? _activeVehicle.readiness : null
    property bool   _vehicleSyncing:    _readiness ? _readiness.status === VehicleReadiness.Status.Syncing : false
    property var    _vehicleInAir:      _activeVehicle ? _activeVehicle.airborne || _activeVehicle.landing : false
    property bool   _rebootRequired:    _activeVehicle ? _activeVehicle.rebootRequired : false
    property bool   _checklistEnabled:  QGroundControl.settingsManager.appSettings.useChecklist.rawValue
    property bool   _preVehicleChecklistActive: _checklistEnabled && !!preVehicleLoader.item && preVehicleLoader.item.hasGroups
    property bool   _preVehiclePassed:  !preVehicleLoader.item || preVehicleLoader.item.allChecksPassed
    property bool   _flownSinceArming:  false
    property bool   _checklistComplete: _activeVehicle ? _activeVehicle.checkListState === Vehicle.CheckListPassed : false
    // The checklist is pre-flight, so an unfinished one is not flagged once armed
    property bool   _checklistWarning:  _checklistEnabled && !!_activeVehicle && !_checklistComplete && !_armed
    // Pre-vehicle checks are the only checks which can be pending while disconnected
    property bool   _preVehicleWarning: _preVehicleChecklistActive && !_preVehiclePassed
    property bool   _anyChecklistWarning: _activeVehicle ? _checklistWarning : _preVehicleWarning
    property int    _healthErrorCount:      _healthAndArmingChecksSupported ?
                                                _activeVehicle.healthAndArmingCheckReport.errorCount : 0
    property int    _healthWarningCount:    _healthAndArmingChecksSupported ?
                                                _activeVehicle.healthAndArmingCheckReport.warningCount : 0

    /// Only problems with the connection are spelled out. Otherwise the background color shows the status.
    readonly property bool showText: !_activeVehicle || _communicationLost
    /// The badges don't take part in the layout, so they can reach above the flight mode
    readonly property real badgesWidth: badgeRow.x + badgeRow.width

    readonly property int tabChecklist: 0
    readonly property int tabMessages:  1
    readonly property int tabStatus:    2

    property int _initialTab: -1

    // Raised when the dropdown is already open and should switch tabs
    signal tabRequested(int tab)

    function dropMainStatusIndicator(showMessages = false) {
        _initialTab = showMessages ? tabMessages : -1
        let overallStatusComponent = _activeVehicle ? overallStatusIndicatorPage : overallStatusOfflineIndicatorPage
        mainWindow.showIndicatorDrawer(overallStatusComponent, control)
        if (_initialTab !== -1) {
            tabRequested(_initialTab)
        }
    }

    QGCPalette { id: qgcPal }

    // Lives here rather than in the dropdown so checklist progress survives the dropdown closing
    Loader {
        id:         preVehicleLoader
        visible:    false
        active:     _checklistEnabled
        source:     "qrc:/qml/QGroundControl/FlyView/PreVehicleCheckList.qml"
    }

    Loader {
        id:         checklistLoader
        visible:    false
        active:     _checklistEnabled && !!_activeVehicle
        source:     "qrc:/qml/QGroundControl/FlyView/PreFlightCheckList.qml"

        // The vehicle may still hold the Passed state of the previous checklist, so sync it to the new one
        onLoaded: {
            if (_activeVehicle) {
                _activeVehicle.checkListState = item.checklistPassed === true ? Vehicle.CheckListPassed : Vehicle.CheckListNotSetup
            }
        }
    }

    Binding {
        target:     checklistLoader.item
        property:   "prerequisitesPassed"
        value:      _preVehiclePassed
        when:       !!checklistLoader.item
    }

    // Each sortie starts with a clean checklist, but only when pre-vehicle checks make the previous one stale.
    // Pre-vehicle checks only support a single vehicle: flights are tracked on the active vehicle only, so one which
    // is airborne or lands while another vehicle is selected does not reset them.
    Connections {
        target: _activeVehicle

        function onAirborneChanged(airborne) {
            if (airborne) {
                _flownSinceArming = true
            }
        }

        function onArmedChanged(armed) {
            if (armed || !_flownSinceArming) {
                return
            }
            _flownSinceArming = false
            if (_preVehicleChecklistActive) {
                preVehicleLoader.item.reset()
                if (checklistLoader.item) {
                    checklistLoader.item.reset()
                }
            }
        }
    }

    on_ActiveVehicleChanged: _flownSinceArming = false

    Item {
        id:                     statusItem
        objectName:             "mainStatusText"
        Layout.fillHeight:      true
        Layout.preferredWidth:  vehicleIcon.width + (showText ? statusLabel.contentWidth + ScreenTools.defaultFontPixelWidth : 0)

        readonly property string text: mainStatusText()

        property string _commLostText:      qsTr("Comms Lost")
        property string _readyToFlyText:    qsTr("Ready")
        property string _notReadyToFlyText: qsTr("Not Ready")
        property string _disconnectedText:  qsTr("Disconnected - Click to manually connect")
        property string _armedText:         qsTr("Armed")
        property string _flyingText:        qsTr("Flying")
        property string _landingText:       qsTr("Landing")

        function mainStatusText() {
            if (_activeVehicle) {
                if (_communicationLost) {
                    _mainStatusBGColor = "red"
                    return statusItem._commLostText
                }

                const readinessStatus = _readiness ? _readiness.status : VehicleReadiness.Status.Unknown
                const healthWarnings = _healthAndArmingChecksSupported &&
                                       _activeVehicle.healthAndArmingCheckReport.hasWarningsOrErrors

                if (_activeVehicle.armed) {
                    if (readinessStatus === VehicleReadiness.Status.NotReady) {
                        _mainStatusBGColor = "red"
                    } else if (healthWarnings || readinessStatus === VehicleReadiness.Status.Unknown || _vehicleSyncing) {
                        _mainStatusBGColor = "yellow"
                    } else {
                        _mainStatusBGColor = "green"
                    }

                    if (_activeVehicle.underway) {
                        return statusItem._flyingText
                    } else if (_activeVehicle.landing) {
                        return statusItem._landingText
                    } else {
                        return statusItem._armedText
                    }
                }

                if (readinessStatus === VehicleReadiness.Status.Ready) {
                    _mainStatusBGColor = healthWarnings ? "yellow" : "green"
                    return statusItem._readyToFlyText
                }
                _mainStatusBGColor = (readinessStatus === VehicleReadiness.Status.NotReady) ? "red" : "yellow"
                return statusItem._notReadyToFlyText
            } else {
                _mainStatusBGColor = qgcPal.brandPrimary
                return statusItem._disconnectedText
            }
        }

        QGCVectorImage {
            id:                     vehicleIcon
            objectName:             "mainStatusVehicleIcon"
            anchors.verticalCenter: parent.verticalCenter
            width:                  _activeVehicle ? height : 0
            height:                 ScreenTools.defaultFontPixelHeight * 2
            source:                 _vehicleIconSource()
            visible:                _activeVehicle

            function _vehicleIconSource() {
                if (!_activeVehicle) {
                    return ""
                }
                if (_activeVehicle.vtol) {
                    return "/qmlimages/VehicleVTOL.svg"
                } else if (_activeVehicle.fixedWing) {
                    return "/qmlimages/VehicleFixedWing.svg"
                } else if (_activeVehicle.multiRotor) {
                    return "/qmlimages/VehicleMultiRotor.svg"
                } else if (_activeVehicle.rover) {
                    return "/qmlimages/VehicleRover.svg"
                } else if (_activeVehicle.sub) {
                    return "/qmlimages/VehicleSub.svg"
                }
                return "/qmlimages/VehicleGeneric.svg"
            }
        }

        QGCLabel {
            id:                     statusLabel
            objectName:             "mainStatusLabel"
            anchors.top:            parent.top
            anchors.bottom:         parent.bottom
            anchors.left:           vehicleIcon.right
            anchors.right:          parent.right
            horizontalAlignment:    Text.AlignHCenter
            verticalAlignment:      Text.AlignVCenter
            text:                   statusItem.text
            color:                  qgcPal.textPrimary
            font.pointSize:         ScreenTools.largeFontPointSize
            visible:                showText
        }

        Row {
            id:                 badgeRow
            anchors.top:        parent.top
            anchors.topMargin:  ScreenTools.toolbarMargin
            x:                  Math.max(0, (vehicleIcon.width - width) / 2)    // Never over the Q button
            spacing:            ScreenTools.defaultFontPixelWidth * 0.25

            Rectangle {
                id:                 firmwareUpdateBadge
                objectName:         "mainStatusFirmwareUpdateBadge"
                width:              height
                height:             severityBadge.height
                radius:             width / 2
                color:              Qt.rgba(1, 1, 1, 0.75)
                visible:            _activeVehicle && !_vehicleSyncing && _activeVehicle.newStableFirmwareVersion !== "" && !_activeVehicle.newStableFirmwareVersionAcknowledged

                QGCColoredImage {
                    anchors.fill:   parent
                    source:         "/res/UpdateAvailable.svg"
                    color:          qgcPal.colorBlue
                }
            }

            // The background is the same color for Ready and Armed
            StatusPill {
                objectName:         "mainStatusArmedBadge"
                text:               qsTr("Armed")
                color:              qgcPal.brandPrimary
                visible:            _armed && !_vehicleInAir && !showText && !_vehicleSyncing
            }

            StatusPill {
                objectName:         "mainStatusRebootBadge"
                text:               qsTr("Reboot")
                color:              qgcPal.colorOrange
                visible:            _rebootRequired && !_vehicleSyncing
            }

            // Other errors or warnings take the severity pill over, so the incomplete checklist gets its own pill beside it
            StatusPill {
                id:                 checklistBadge
                objectName:         "mainStatusChecklistBadge"
                text:               qsTr("Pre-Flight")
                color:              qgcPal.warningIndicator
                visible:            !_vehicleSyncing && _anyChecklistWarning && !severityBadge.namesChecklist
            }

            // Worst state across the dropdown tabs: messages, health and arming checks, and the pre-flight checklist
            SeverityPill {
                id:                 severityBadge
                objectName:         "mainStatusSeverityBadge"
                errorCount:         _activeVehicle ? _activeVehicle.unreadCriticalMessageCount + _healthErrorCount : 0
                warningCount:       _activeVehicle ? _activeVehicle.unreadWarningMessageCount + _healthWarningCount +
                                                     (_checklistWarning ? 1 : 0) : (_preVehicleWarning ? 1 : 0)
                unreadCount:        _activeVehicle ? _activeVehicle.unreadMessageCount : 0
                warningLabel:       namesChecklist ? qsTr("Pre-Flight") : qsTr("Warning")
                visible:            !_vehicleSyncing && text.length > 0

                readonly property bool namesChecklist: _anyChecklistWarning && severity === "warning" && warningCount === 1
            }

            // Takes the place of every other badge until initial connect completes
            StatusPill {
                id:                 vehicleSyncBadge
                objectName:         "mainStatusVehicleSyncBadge"
                text:               qsTr("Vehicle Sync")
                color:              qgcPal.warningIndicator
                visible:            _vehicleSyncing
            }
        }

        QGCMouseArea {
            anchors.fill:   badgeRow
            onClicked:      dropMainStatusIndicator()
        }

        QGCMouseArea {
            anchors.fill:   parent
            onClicked:      dropMainStatusIndicator()
        }
    }

    Component {
        id: overallStatusOfflineIndicatorPage

        MainStatusIndicatorOfflinePage {
            preVehicleChecklistLoader:  preVehicleLoader
            showChecklist:      _preVehicleChecklistActive

            Component.onCompleted:   mainWindow.suppressCriticalVehicleMessages = true
            Component.onDestruction: mainWindow.suppressCriticalVehicleMessages = false
        }
    }

    Component {
        id: overallStatusIndicatorPage

        ToolIndicatorPage {
            waitForParameters:  false
            fillWindow:         true
            contentComponent:   mainStatusContentComponent
        }
    }

    Component {
        id: mainStatusContentComponent

        ColumnLayout {
            id:         mainLayout
            spacing:    _spacing

            property bool parametersReady: QGroundControl.multiVehicleManager.parameterReadyVehicleAvailable

            // Only the Messages tab shows critical messages, so only then is the popup redundant
            Binding {
                target:     mainWindow
                property:   "suppressCriticalVehicleMessages"
                value:      mainLayout.visible && statusTabs.currentIndex === control.tabMessages
            }

            Connections {
                target: control
                function onTabRequested(tab) { statusTabs.currentIndex = tab }
            }

            QGCLabel {
                objectName:     "mainStatusDropdownText"
                text:           statusItem.text
                font.pointSize: ScreenTools.mediumFontPointSize
            }

            QGCGroupBox {
                Layout.fillWidth:   true
                heading:            qsTr("Commands")
                showDividers:       false
                // Stop controls must stay reachable without parameters
                visible:            parametersReady || _guidedController.showEmergencyStop || _guidedController.showDisarm || _rebootRequired

                Flow {
                    Layout.fillWidth:   true
                    spacing:            ScreenTools.defaultFontPixelWidth

                    QGCDelayButton {
                        objectName: "mainStatusArmButton"
                        enabled:    _armed || (_guidedController.showArm && _guidedController.armReady)
                        text:       _armed ? qsTr("Disarm") : qsTr("Arm")
                        visible:    _armed ? _guidedController.showDisarm : parametersReady

                        onActivated: {
                            _activeVehicle.armed = !_armed
                            mainWindow.closeIndicatorDrawer()
                        }
                    }

                    QGCButton {
                        objectName:         "mainStatusEmergencyStopButton"
                        text:               qsTr("Emergency Stop")
                        backgroundColor:    qgcPal.colorRed
                        textColor:          qgcPal.accentText
                        fontWeight:         Font.Bold
                        visible:            _guidedController.showEmergencyStop

                        onClicked: {
                            _guidedController.confirmAction(_guidedController.actionEmergencyStop)
                            mainWindow.closeIndicatorDrawer()
                        }
                    }

                    QGCDelayButton {
                        text:       qsTr("Force Arm")
                        visible:    parametersReady && _guidedController.showForceArm

                        onActivated: {
                            _activeVehicle.forceArm()
                            mainWindow.closeIndicatorDrawer()
                        }
                    }

                    LabelledComboBox {
                        id:                 primaryLinkCombo
                        label:              qsTr("Primary Link")
                        alternateText:      _primaryLinkName
                        visible:            parametersReady && _activeVehicle && _activeVehicle.vehicleLinkManager.linkNames.length > 1

                        property var    _rgLinkNames:       _activeVehicle ? _activeVehicle.vehicleLinkManager.linkNames : [ ]
                        property var    _rgLinkStatus:      _activeVehicle ? _activeVehicle.vehicleLinkManager.linkStatuses : [ ]
                        property string _primaryLinkName:   _activeVehicle ? _activeVehicle.vehicleLinkManager.primaryLinkName : ""

                        function updateComboModel() {
                            let linkModel = []
                            for (let i = 0; i < _rgLinkNames.length; i++) {
                                let linkStatus = _rgLinkStatus[i]
                                linkModel.push(_rgLinkNames[i] + (linkStatus === "" ? "" : " " + _rgLinkStatus[i]))
                            }
                            primaryLinkCombo.model = linkModel
                            primaryLinkCombo.currentIndex = -1
                        }

                        Component.onCompleted:  updateComboModel()
                        on_RgLinkNamesChanged:  updateComboModel()
                        on_RgLinkStatusChanged: updateComboModel()

                        onActivated:    (index) => {
                            _activeVehicle.vehicleLinkManager.primaryLinkName = _rgLinkNames[index]; currentIndex = -1
                            mainWindow.closeIndicatorDrawer()
                        }
                    }

                    QGCLabel {
                        width:                  ScreenTools.defaultFontPixelWidth * 16
                        height:                 rebootButton.height
                        text:                   qsTr("Reboot required for changes to take effect")
                        font.pointSize:         ScreenTools.smallFontPointSize
                        wrapMode:               Text.WordWrap
                        elide:                  Text.ElideRight
                        horizontalAlignment:    Text.AlignRight
                        visible:                _rebootRequired && !_armed
                    }

                    QGCLabel {
                        objectName:             "mainStatusRebootDisarmLabel"
                        width:                  ScreenTools.defaultFontPixelWidth * 16
                        height:                 rebootButton.height
                        text:                   qsTr("Reboot required. Disarm vehicle first.")
                        font.pointSize:         ScreenTools.smallFontPointSize
                        wrapMode:               Text.WordWrap
                        elide:                  Text.ElideRight
                        horizontalAlignment:    Text.AlignRight
                        visible:                _rebootRequired && _armed
                    }

                    QGCDelayButton {
                        id:         rebootButton
                        objectName: "mainStatusRebootButton"
                        text:       qsTr("Reboot Vehicle")
                        visible:    _rebootRequired && !_armed

                        onActivated: {
                            _activeVehicle.rebootVehicle()
                            mainWindow.closeIndicatorDrawer()
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth:   true
                spacing:            ScreenTools.defaultFontPixelWidth
                visible:            _activeVehicle && _activeVehicle.newStableFirmwareVersion !== ""

                QGCLabel {
                    objectName:         "mainStatusFirmwareUpdateLabel"
                    text:               _activeVehicle ? qsTr("Firmware update available: %1.%2.%3 → %4")
                                                             .arg(_activeVehicle.firmwareMajorVersion)
                                                             .arg(_activeVehicle.firmwareMinorVersion)
                                                             .arg(_activeVehicle.firmwarePatchVersion)
                                                             .arg(_activeVehicle.newStableFirmwareVersion) : ""
                }

                QGCButton {
                    objectName:     "mainStatusFirmwareUpdateAckButton"
                    small:          true
                    text:           qsTr("Acknowledge and Hide")
                    visible:        _activeVehicle && !_activeVehicle.newStableFirmwareVersionAcknowledged
                    onClicked:      _activeVehicle.acknowledgeNewStableFirmwareVersion()
                }
            }

            QGCGroupBox {
                id:                 statusTabs
                wrapTabs:           true
                Layout.fillWidth:   true
                showDividers:       false
                contentSpacing:     _spacing

                Component.onCompleted: {
                    if (control._initialTab !== -1) {
                        currentIndex = control._initialTab
                    } else {
                        currentIndex = (_checklistEnabled && !_checklistComplete) ? control.tabChecklist : control.tabStatus
                    }
                }

                QGCGroupBoxTab {
                    title:              qsTr("Pre-Flight Checklist")
                    buttonObjectName:   "mainStatusChecklistTab"
                    tabVisible:         _checklistEnabled
                    badge: StatusPill {
                        objectName: "mainStatusChecklistTabBadge"
                        text:       _checklistComplete ? qsTr("Passed") : qsTr("In Progress")
                        color:      _checklistComplete ? QGroundControl.globalPalette.successIndicator : QGroundControl.globalPalette.warningIndicator
                    }

                    MainStatusChecklistHost {
                        loader:     preVehicleLoader
                        visible:    _preVehicleChecklistActive
                    }

                    MainStatusChecklistHost {
                        loader: checklistLoader
                    }
                }

                QGCGroupBoxTab {
                    title:              qsTr("Vehicle Messages")
                    buttonObjectName:   "mainStatusMessagesTab"
                    badge: SeverityPill {
                        objectName:     "mainStatusMessagesTabBadge"
                        errorCount:     _activeVehicle ? _activeVehicle.unreadCriticalMessageCount : 0
                        warningCount:   _activeVehicle ? _activeVehicle.unreadWarningMessageCount : 0
                        unreadCount:    _activeVehicle ? _activeVehicle.unreadMessageCount : 0
                    }

                    ColumnLayout {
                        Layout.fillWidth:   true
                        spacing:            ScreenTools.defaultFontPixelHeight / 4

                        RowLayout {
                            Layout.fillWidth:   true
                            spacing:            ScreenTools.defaultFontPixelWidth / 2
                            visible:            !vehicleMessageList.noMessages

                            Item { Layout.fillWidth: true }

                            QGCButton {
                                objectName:     "vehicleMessagesMarkReadButton"
                                small:          true
                                text:           qsTr("Mark as Read")
                                visible:        _activeVehicle && _activeVehicle.hasUnreadMessages
                                onClicked:      _activeVehicle.markMessagesRead()
                            }

                            QGCButton {
                                objectName:     "vehicleMessagesClearButton"
                                small:          true
                                text:           qsTr("Clear")
                                onClicked: {
                                    _activeVehicle.clearMessages()
                                    mainWindow.closeIndicatorDrawer()
                                }
                            }
                        }

                        VehicleMessageList {
                            id:                 vehicleMessageList
                            Layout.fillWidth:   true
                            visible:            !noMessages
                        }

                        QGCLabel {
                            text:       qsTr("No new vehicle messages")
                            visible:    vehicleMessageList.noMessages
                        }
                    }
                }

                QGCGroupBoxTab {
                    title:              qsTr("Overall Status")
                    buttonObjectName:   "mainStatusOverallStatusTab"
                    badge: SeverityPill {
                        objectName:     "mainStatusOverallStatusTabBadge"
                        errorCount:     _healthErrorCount
                        warningCount:   _healthWarningCount
                    }

                    GridLayout {
                        id:             sensorStatusGrid
                        rowSpacing:     _spacing
                        columnSpacing:  _spacing
                        rows:           _activeVehicle ? _activeVehicle.sysStatusSensorInfo.sensorNames.length : 0
                        flow:           GridLayout.TopToBottom
                        visible:        parametersReady && !_healthAndArmingChecksSupported

                        Repeater {
                            model: _activeVehicle ? _activeVehicle.sysStatusSensorInfo.sensorNames : []
                            QGCLabel { text: modelData }
                        }

                        Repeater {
                            model: _activeVehicle ? _activeVehicle.sysStatusSensorInfo.sensorStatus : []
                            QGCLabel { text: modelData }
                        }
                    }

                    ColumnLayout {
                        id:                 overallStatusList
                        Layout.fillWidth:   true
                        spacing:            _spacing
                        visible:            parametersReady && _healthAndArmingChecksSupported &&
                                            _activeVehicle.healthAndArmingCheckReport.problemsForCurrentMode.count > 0

                        QGCButton {
                            objectName:         "healthChecksAcknowledgeAllButton"
                            Layout.alignment:   Qt.AlignRight
                            small:              true
                            text:               qsTr("Acknowledge All Warnings")
                            visible:            _healthWarningCount > 0
                            onClicked:          _activeVehicle.healthAndArmingCheckReport.acknowledgeAllWarnings()
                        }

                        // List health and arming checks
                        Repeater {
                            model:      _activeVehicle ? _activeVehicle.healthAndArmingCheckReport.problemsForCurrentMode : null
                            delegate:   listdelegate
                        }
                    }

                    QGCLabel {
                        text:       parametersReady ? qsTr("No status issues") : qsTr("Waiting for parameters...")
                        visible:    !sensorStatusGrid.visible && !overallStatusList.visible
                    }
                }
            }

            Component {
                id: listdelegate

                ColumnLayout {
                    Layout.fillWidth:   true
                    spacing:            0

                    RowLayout {
                        Layout.fillWidth:   true
                        spacing:            ScreenTools.defaultFontPixelHeight

                        QGCLabel {
                            id:                     message
                            Layout.fillWidth:       true
                            text:                   object.message
                            textFormat:             TextEdit.RichText
                            wrapMode:               Text.WordWrap
                            color:                  object.severity == 'error' ? qgcPal.errorText : (object.severity == 'warning' && !object.acknowledged) ? qgcPal.warningText : qgcPal.textPrimary
                            opacity:                object.acknowledged ? 0.6 : 1
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    if (object.description != "")
                                        object.expanded = !object.expanded
                                }
                            }
                        }

                        QGCLabel {
                            Layout.alignment:       Qt.AlignVCenter
                            text:                   qsTr("Acknowledged")
                            font.pointSize:         ScreenTools.smallFontPointSize
                            opacity:                0.6
                            visible:                object.acknowledged
                        }

                        QGCColoredImage {
                            id:                     arrowDownIndicator
                            Layout.alignment:       Qt.AlignVCenter
                            Layout.preferredHeight: 1.5 * ScreenTools.defaultFontPixelWidth
                            Layout.preferredWidth:  Layout.preferredHeight
                            source:                 "/qmlimages/arrow-down.png"
                            color:                  qgcPal.textPrimary
                            visible:                object.description != ""
                            MouseArea {
                                anchors.fill:       parent
                                onClicked:          object.expanded = !object.expanded
                            }
                        }
                    }

                    QGCLabel {
                        id:                 description
                        Layout.fillWidth:   true
                        text:               object.description
                        textFormat:         TextEdit.RichText
                        wrapMode:           Text.WordWrap
                        clip:               true
                        visible:            object.expanded

                        property var fact:  null

                        onLinkActivated: (link) => {
                            if (link.startsWith('param://')) {
                                var paramName = link.substr(8);
                                fact = controller.getParameterFact(-1, paramName, true)
                                if (fact != null) {
                                    paramEditorDialogFactory.open()
                                }
                            } else {
                                Qt.openUrlExternally(link);
                            }
                        }

                        FactPanelController {
                            id: controller
                        }

                        QGCPopupDialogFactory {
                            id: paramEditorDialogFactory

                            dialogComponent: paramEditorDialogComponent
                        }

                        Component {
                            id: paramEditorDialogComponent

                            ParameterEditorDialog {
                                title:          qsTr("Edit Parameter")
                                fact:           description.fact
                                destroyOnClose: true
                            }
                        }
                    }
                }
            }
        }
    }
}
