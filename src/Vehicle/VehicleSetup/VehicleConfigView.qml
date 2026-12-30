import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

Rectangle {
    id:             vehicleConfigView
    objectName:     "vehicleConfig_root"
    color:          qgcPal.window
    z:      QGroundControl.zOrderTopMost

    // This need to block click event leakage to underlying map.
    DeadMouseArea {
        anchors.fill: parent
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    readonly property real      _defaultTextHeight: ScreenTools.defaultFontPixelHeight
    readonly property real      _defaultTextWidth:  ScreenTools.defaultFontPixelWidth
    readonly property real      _horizontalMargin:  _defaultTextWidth / 2
    readonly property real      _verticalMargin:    _defaultTextHeight / 2
    readonly property real      _buttonWidth:       _defaultTextWidth * 18
    readonly property string    _armedVehicleText:  qsTr("This operation cannot be performed while the vehicle is armed.")

    property var    _activeVehicle:                 QGroundControl.multiVehicleManager.activeVehicle
    property bool   _vehicleArmed:                  _activeVehicle ? _activeVehicle.armed : false
    property string _messagePanelText:              qsTr("missing message panel text")
    property bool   _fullParameterVehicleAvailable: _activeVehicle && QGroundControl.multiVehicleManager.parameterReadyVehicleAvailable && !_activeVehicle.parameterManager.missingParameters
    readonly property var _components:              _fullParameterVehicleAvailable ? _activeVehicle.autopilotPlugin.vehicleComponents : []
    property var    _corePlugin:                    QGroundControl.corePlugin

    // Sidebar state
    property int    _selectedComponentIndex: -1     // -1 = summary or special button
    property string _selectedSpecial:        ""     // "summary", "parameters", "firmware", "opticalflow"
    property bool   _showingPrereqMessage:   false  // Panel area shows prerequisite message instead of selected component
    property string _searchQuery:            ""
    property real   _fullListWidth:          0      // Button column width with no search active

    /// True when the view is too narrow to keep the sidebar beside the page, so it slides over the page instead
    readonly property bool sidebarCollapsible: width < ScreenTools.narrowViewWidth
    property bool sidebarOpen: false
    /// Name of the page being shown
    readonly property string pageTitle: {
        switch (_selectedSpecial) {
        case "summary":
            return summaryButton.text
        case "parameters":
            return parametersButton.text
        case "firmware":
            return firmwareButton.text
        case "opticalflow":
            return opticalFlowButton.text
        }
        return _selectedComponentIndex >= 0 && _selectedComponentIndex < _components.length ? _components[_selectedComponentIndex].name : ""
    }

    onSidebarCollapsibleChanged: closeSidebar()

    function closeSidebar() {
        if (!sidebarOpen) {
            return
        }
        sidebarOpen = false
        // Dismisses the on-screen keyboard
        searchField.focus = false
    }

    Binding on _fullListWidth {
        when: vehicleConfigView._searchQuery.trim() === ""
        value: buttonColumn.implicitWidth
        restoreMode: Binding.RestoreNone
    }

    function _componentMatchesSearch(component) {
        if (_searchQuery.trim() === "") return true
        var query = _searchQuery.toLowerCase().trim()
        if (component.name.toLowerCase().indexOf(query) !== -1) return true
        var componentKeywords = component.searchKeywords
        if (componentKeywords) {
            for (var k = 0; k < componentKeywords.length; k++) {
                if (componentKeywords[k].toLowerCase().indexOf(query) !== -1) {
                    return true
                }
            }
        }
        return false
    }

    function _componentVisible(component) {
        if (!component || component.setupSource.toString() === "") {
            return false
        }
        return _searchQuery.trim() === "" || _componentMatchesSearch(component)
    }

    function _anyComponentVisible() {
        return _components.some(_componentVisible)
    }

    /// The components grouped by the section each one names, in the order the plugin lists them
    function _groupBySection(components) {
        const sections = []
        for (const component of components) {
            let section = sections.find(candidate => candidate.name === component.section)
            if (!section) {
                section = { name: component.section, components: [] }
                sections.push(section)
            }
            section.components.push(component)
        }
        return sections
    }

    function showSummaryPanel() {
        closeSidebar()
        if (mainWindow.allowViewSwitch()) {
            _showSummaryPanel()
        }
    }

    function _showSummaryPanel() {
        _selectedSpecial = "summary"
        _selectedComponentIndex = -1
        if (_fullParameterVehicleAvailable) {
            if (_activeVehicle.autopilotPlugin.vehicleComponents.length === 0) {
                panelLoader.setSourceComponent(noComponentsVehicleSummaryComponent)
            } else {
                panelLoader.setSource("qrc:/qml/QGroundControl/VehicleSetup/VehicleSummary.qml")
            }
        } else if (QGroundControl.multiVehicleManager.parameterReadyVehicleAvailable) {
            panelLoader.setSourceComponent(missingParametersVehicleSummaryComponent)
        } else {
            panelLoader.setSourceComponent(disconnectedVehicleAndParamsSummaryComponent)
        }
    }

    function showPanel(specialName, qmlSource) {
        closeSidebar()
        if (_selectedSpecial === specialName) {
            return
        }
        if (mainWindow.allowViewSwitch()) {
            _selectedSpecial = specialName
            _selectedComponentIndex = -1
            panelLoader.setSource(qmlSource)
        }
    }

    function _navigateToComponent(compIndex) {
        closeSidebar()
        if (!mainWindow.allowViewSwitch()) return
        if (!_fullParameterVehicleAvailable) return

        if (compIndex < 0 || compIndex >= _components.length) return
        var vehicleComponent = _components[compIndex]

        _selectedSpecial = ""

        var autopilotPlugin = _activeVehicle.autopilotPlugin
        var prereq = autopilotPlugin.prerequisiteSetup(vehicleComponent)
        if (prereq !== "") {
            // Selection state still updates so the sidebar highlights normally;
            // only the panel area shows the prerequisite message
            _selectedComponentIndex = compIndex
            _showingPrereqMessage = true
            _messagePanelText = qsTr("%1 setup must be completed prior to %2 setup.").arg(prereq).arg(vehicleComponent.name)
            panelLoader.setSourceComponent(messagePanelComponent)
            return
        }

        if (_selectedComponentIndex !== compIndex || _showingPrereqMessage) {
            _selectedComponentIndex = compIndex
            _showingPrereqMessage = false
            panelLoader.setSource(vehicleComponent.setupSource, vehicleComponent)
        }
    }

    function showParametersPanel() {
        showPanel("parameters", "qrc:/qml/QGroundControl/VehicleSetup/SetupParameterEditor.qml")
    }

    function showVehicleComponentPanel(vehicleComponent) {
        if (!mainWindow.allowViewSwitch()) return
        if (!_fullParameterVehicleAvailable) return

        _navigateToComponent(_components.indexOf(vehicleComponent))
    }

    Component.onCompleted: _showSummaryPanel()

    Connections {
        target: QGroundControl.corePlugin
        function onShowAdvancedUIChanged(showAdvancedUI) {
            if (!showAdvancedUI) {
                _showSummaryPanel()
            }
        }
    }

    Connections {
        target: QGroundControl.multiVehicleManager
        function onParameterReadyVehicleAvailableChanged(parametersReady) {
            if (parametersReady || _selectedSpecial === "summary" || _selectedSpecial !== "firmware") {
                _showSummaryPanel()
            }
        }
    }

    Connections {
        target:                 panelLoader.item
        ignoreUnknownSignals:   true

        function onComponentRequested(vehicleComponent) {
            showVehicleComponentPanel(vehicleComponent)
        }
    }

    Component {
        id: noComponentsVehicleSummaryComponent
        Rectangle {
            color: qgcPal.windowCard
            QGCLabel {
                anchors.margins:        _defaultTextWidth * 2
                anchors.fill:           parent
                verticalAlignment:      Text.AlignVCenter
                horizontalAlignment:    Text.AlignHCenter
                wrapMode:               Text.WordWrap
                font.pointSize:         ScreenTools.mediumFontPointSize
                text:                   qsTr("%1 does not currently support configuration of your vehicle. If your vehicle is already configured you can still Fly.").arg(QGroundControl.appName)
            }
        }
    }

    Component {
        id: disconnectedVehicleAndParamsSummaryComponent
        Rectangle {
            id: disconnectedRect
            color: qgcPal.windowCard
            Column {
                anchors.centerIn:   parent
                spacing:            ScreenTools.defaultFontPixelHeight
                QGCLabel {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width:              disconnectedRect.width - _defaultTextWidth * 4
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode:           Text.WordWrap
                    font.pointSize:     ScreenTools.largeFontPointSize
                    text:               !_activeVehicle
                                            ? qsTr("Vehicle configuration pages will display after you connect your vehicle and parameters have been downloaded.")
                                            : (_activeVehicle.parameterManager.parameterDownloadSkipped
                                                ? qsTr("Parameter download was skipped because the vehicle is armed. Configuration pages will be available after parameters are downloaded.")
                                                : qsTr("Waiting for vehicle parameters to download…"))
                }
                QGCButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text:       qsTr("Download Parameters")
                    visible:    _activeVehicle && _activeVehicle.parameterManager.parameterDownloadSkipped
                    enabled:    _activeVehicle && _activeVehicle.parameterManager.parameterDownloadSkipped && _activeVehicle.parameterManager.loadProgress === 0
                    onClicked:  _activeVehicle.parameterManager.refreshAllParameters()
                }
            }
        }
    }

    Component {
        id: missingParametersVehicleSummaryComponent

        Rectangle {
            color: qgcPal.windowCard

            QGCLabel {
                anchors.margins:        _defaultTextWidth * 2
                anchors.fill:           parent
                verticalAlignment:      Text.AlignVCenter
                horizontalAlignment:    Text.AlignHCenter
                wrapMode:               Text.WordWrap
                font.pointSize:         ScreenTools.mediumFontPointSize
                text:                   qsTr("Vehicle did not return the full parameter list. ") +
                                        qsTr("As a result, the configuration pages are not available.")
            }
        }
    }

    Component {
        id: messagePanelComponent

        Item {
            objectName: "vehicleConfig_messagePanel"

            QGCLabel {
                anchors.margins:        _defaultTextWidth * 2
                anchors.fill:           parent
                verticalAlignment:      Text.AlignVCenter
                horizontalAlignment:    Text.AlignHCenter
                wrapMode:               Text.WordWrap
                font.pointSize:         ScreenTools.mediumFontPointSize
                text:                   _messagePanelText
            }
        }
    }

    // Dims the page under the open sidebar, and closes the sidebar when clicked
    Rectangle {
        objectName: "vehicleConfig_sidebarScrim"
        anchors.fill: parent
        z: 1
        color: "black"
        opacity: 0.5
        visible: sidebarCollapsible && sidebarOpen

        DeadMouseArea {
            anchors.fill: parent
            onClicked: closeSidebar()
        }
    }

    Rectangle {
        anchors.fill:       leftPanel
        anchors.margins:    -_horizontalMargin * 2
        z:                  leftPanel.z
        visible:            leftPanel.visible
        color:              qgcPal.windowPanel
        border.color:       qgcPal.borderSubtle
        radius:             ScreenTools.defaultBorderRadius

        // Keeps clicks between the buttons from reaching the scrim
        DeadMouseArea {
            anchors.fill: parent
        }
    }

    ColumnLayout {
        id:                 leftPanel
        objectName:         "vehicleConfig_sidebar"
        x:                  _shownX - (sidebarCollapsible ? (1 - _openFraction) * (_shownX + width + _horizontalMargin * 2) : 0)
        z:                  2
        visible:            !sidebarCollapsible || _openFraction > 0
        width:              Math.max(buttonColumn.implicitWidth, _fullListWidth, ScreenTools.isMobile ? 0 : ScreenTools.defaultFontPixelWidth * 22)
        anchors.topMargin:  _verticalMargin * 1.5
        anchors.bottomMargin: _verticalMargin * 1.5
        anchors.top:        parent.top
        anchors.bottom:     parent.bottom
        spacing:            _verticalMargin / 2

        readonly property real _shownX: _horizontalMargin * 3
        // Animated in place of x, which also changes with the widths of the view and the list
        property real _openFraction: sidebarOpen ? 1 : 0

        Behavior on _openFraction {
            NumberAnimation { duration: 150; easing.type: Easing.OutQuad }
        }

        QGCTextField {
            id:                 searchField
            objectName:         "vehicleConfig_searchField"
            Layout.fillWidth:   true
            placeholderText:    qsTr("Search configuration...")
            visible:            _fullParameterVehicleAvailable

            onTextChanged: {
                vehicleConfigView._searchQuery = text
            }
        }

        QGCFlickable {
            objectName:         "vehicleConfig_sidebarFlickable"
            Layout.fillWidth:   true
            Layout.fillHeight:  true
            contentHeight:      buttonColumn.height + _verticalMargin
            flickableDirection:  Flickable.VerticalFlick
            clip:               true

            ColumnLayout {
                id:         buttonColumn
                width:      parent.width
                spacing:    0

                // Summary button
                ConfigButton {
                    id:                 summaryButton
                    objectName:         "vehicleConfig_summary"
                    icon.source:        "/qmlimages/VehicleSummaryIcon.png"
                    checked:            vehicleConfigView._selectedSpecial === "summary"
                    text:               qsTr("Overview")
                    Layout.fillWidth:   true
                    visible:            vehicleConfigView._searchQuery.trim() === ""

                    onClicked: showSummaryPanel()
                }

                // When the component group is empty only this divider shows, not the second one
                SidebarDivider {
                    objectName: "vehicleConfig_summaryDivider"
                    visible:    summaryButton.visible &&
                                (vehicleConfigView._anyComponentVisible() || opticalFlowButton.visible ||
                                 parametersButton.visible || firmwareButton.visible)
                }

                Repeater {
                    model: vehicleConfigView._groupBySection(vehicleConfigView._components)

                    ColumnLayout {
                        id: sectionColumn
                        Layout.fillWidth: true
                        spacing: 0

                        required property var modelData

                        QGCCaptionLabel {
                            objectName: "vehicleConfig_section_" + text
                            Layout.topMargin: ScreenTools.defaultFontPixelHeight / 2
                            Layout.bottomMargin: ScreenTools.defaultFontPixelHeight / 4
                            Layout.leftMargin: ScreenTools.defaultFontPixelWidth * 0.75
                            text: sectionColumn.modelData.name
                            visible: sectionColumn.modelData.components.some(vehicleConfigView._componentVisible)
                        }

                        Repeater {
                            model: sectionColumn.modelData.components

                            ConfigButton {
                                id: componentButton
                                objectName: "vehicleConfig_comp_" + text.replace(/ /g, "")
                                Layout.fillWidth: true
                                icon.source: modelData ? modelData.iconResource : ""
                                setupComplete: modelData ? modelData.setupComplete : true
                                text: modelData ? modelData.name : ""
                                checked: vehicleConfigView._selectedComponentIndex === _componentIndex && vehicleConfigView._selectedSpecial === ""
                                visible: vehicleConfigView._componentVisible(modelData)

                                required property var modelData

                                readonly property int _componentIndex: vehicleConfigView._components.indexOf(modelData)

                                onClicked: vehicleConfigView._navigateToComponent(_componentIndex)
                            }
                        }
                    }
                }

                SidebarDivider {
                    objectName: "vehicleConfig_componentsDivider"
                    visible:    vehicleConfigView._anyComponentVisible() &&
                                (opticalFlowButton.visible || parametersButton.visible || firmwareButton.visible)
                }

                // Optical Flow (special)
                ConfigButton {
                    id:                 opticalFlowButton
                    visible:            _activeVehicle ? _activeVehicle.flowImageIndex > 0 && vehicleConfigView._searchQuery.trim() === "" : false
                    text:               qsTr("Optical Flow")
                    Layout.fillWidth:   true
                    checked:            vehicleConfigView._selectedSpecial === "opticalflow"
                    onClicked:          showPanel("opticalflow", "qrc:/qml/QGroundControl/VehicleSetup/OpticalFlowSensor.qml")
                }

                ConfigButton {
                    id:                 parametersButton
                    objectName:         "vehicleConfig_parametersButton"
                    visible:            QGroundControl.multiVehicleManager.parameterReadyVehicleAvailable &&
                                        !_activeVehicle.usingHighLatencyLink &&
                                        _corePlugin.showAdvancedUI &&
                                        vehicleConfigView._searchQuery.trim() === ""
                    text:               qsTr("Parameters")
                    Layout.fillWidth:   true
                    icon.source:        "/qmlimages/subMenuButtonImage.png"
                    checked:            vehicleConfigView._selectedSpecial === "parameters"
                    onClicked:          showPanel("parameters", "qrc:/qml/QGroundControl/VehicleSetup/SetupParameterEditor.qml")
                }

                ConfigButton {
                    id:                 firmwareButton
                    objectName:         "vehicleConfig_firmwareButton"
                    icon.source:        "/qmlimages/FirmwareUpgradeIcon.png"
                    visible:            !ScreenTools.isMobile && _corePlugin.options.showFirmwareUpgrade &&
                                        vehicleConfigView._searchQuery.trim() === ""
                    text:               qsTr("Firmware")
                    Layout.fillWidth:   true
                    checked:            vehicleConfigView._selectedSpecial === "firmware"

                    onClicked: showPanel("firmware", "qrc:/qml/QGroundControl/VehicleSetup/FirmwareUpgrade.qml")
                }
            }
        }
    }

    Loader {
        id:                     panelLoader
        objectName:             "vehicleConfig_panelLoader"
        anchors.topMargin:      _verticalMargin
        anchors.bottomMargin:   _verticalMargin
        anchors.leftMargin:     sidebarCollapsible ? _horizontalMargin : _horizontalMargin * 4
        anchors.rightMargin:    _horizontalMargin
        anchors.left:           sidebarCollapsible ? parent.left : leftPanel.right
        anchors.right:          parent.right
        anchors.top:            parent.top
        anchors.bottom:         parent.bottom

        function setSource(source, vehicleComponent) {
            panelLoader.source = ""
            panelLoader.vehicleComponent = vehicleComponent
            panelLoader.source = source
        }

        function setSourceComponent(sourceComponent, vehicleComponent) {
            panelLoader.sourceComponent = undefined
            panelLoader.vehicleComponent = vehicleComponent
            panelLoader.sourceComponent = sourceComponent
        }

        property var vehicleComponent
    }
}
