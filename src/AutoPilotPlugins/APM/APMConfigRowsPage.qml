import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls

import "../Common/ConfigRows.js" as ConfigRows
import "APMSerialBaud.js" as SerialBaud

/// Setup page built from ConfigRows.js row definitions, shared by the ArduPilot row pages. Rows and cells can add:
/// Row:  warnOnly?      the row only warns
///       batteryIndex?  0-based battery the row's calc cells calculate for
///       alwaysShown?   the Active filter leaves the row shown
/// Cell: severity?      marks an action: a string for a fixed action, or a map of raw values to a severity key
///       showWhen?      [condition, ...] in the activeWhen form. The cell shows only while all hold.
///       showWhenAny?   [[condition, ...], ...] in the activeWhenAny form. The cell shows only while one list holds.
///       calc?          "voltageDivider" | "ampsPerVolt" adds the matching calculator
///       autoTuneSwitch? true shows the RC channel whose switch starts AutoTune, in a cell with no param
///       baudRate?      true for a SERIALn_BAUD cell, which also shows a value ArduPilot takes as the exact baud rate
SetupPage {
    id: rowsPage

    pageComponent: pageComponent

    /// Rows in the ConfigRows.js schema
    required property var rowDefinitions
    /// Prefix of the test hook objectNames
    required property string objectNamePrefix
    property var filterLabels: [qsTr("All"), qsTr("Active")]
    /// %1 is the shown count and %2 the total
    property string filteredSummary: qsTr("Showing %1 of %2 settings.")
    /// %1 is the total
    property string allSummary: qsTr("Showing all %1 settings.")
    /// Rows without activeWhen conditions are always active, so a page of them has nothing to filter
    property bool showFilter: true
    property bool showSeverityLegend: false
    property string pageNote: ""
    property bool showActiveOnly: false
    /// Shown below the rows, for page content that is not a parameter row
    property Component footerComponent
    /// The page's FactPanelController, for a footer
    readonly property alias factController: controller

    // Parameter values when the page first showed them, so a reboot is only flagged after a change
    property var _initialValues: Object.create(null)

    readonly property var _vehicle: controller.vehicle
    readonly property var _rows: ConfigRows.visibleRows(
        rowDefinitions,
        {
            "multiRotor": _vehicle ? _vehicle.multiRotor : false,
            "fixedWing": _vehicle ? _vehicle.fixedWing : false,
            "vtol": _vehicle ? _vehicle.vtol : false,
            "rover": _vehicle ? _vehicle.rover : false,
            "sub": _vehicle ? _vehicle.sub : false
        },
        function (name) { return controller.parameterExists(-1, name) })
    readonly property var _groups: ConfigRows.groupRows(_rows)
    readonly property int _availableCount: _rows.filter(row => _rowAvailable(row)).length
    readonly property int _shownCount: {
        let count = 0
        for (const row of _rows) {
            if (_rowShown(row)) {
                count++
            }
        }
        return count
    }

    function _fact(name) {
        return controller.getParameterFact(-1, name, false)
    }

    function _rawValueOf(name) {
        const fact = _fact(name)
        return fact ? fact.rawValue : undefined
    }

    function _rowActive(row) {
        return ConfigRows.isRowActive(row, _rawValueOf)
    }

    // A row whose cells all wait on other settings has nothing to show
    function _rowAvailable(row) {
        return row.cells.some(cell => _cellShown(cell))
    }

    function _rowShown(row) {
        return _rowAvailable(row) && (!showActiveOnly || row.alwaysShown === true || _rowActive(row))
    }

    function _groupShown(group) {
        return group.rows.some(row => _rowShown(row))
    }

    function _hasShownRowAbove(row) {
        const group = _groups.find(candidate => candidate.rows.some(other => other.id === row.id))
        return !!group && ConfigRows.hasShownRowAbove(group.rows, row, _rowShown)
    }

    // ArduPilot reports each battery monitor instance under its 0-based index
    function _hasBatteryTelemetry(batteryIndex) {
        const batteries = _vehicle ? _vehicle.batteries : null
        for (let i = 0; batteries && i < batteries.count; i++) {
            if (batteries.get(i).id.rawValue === batteryIndex) {
                return true
            }
        }
        return false
    }

    function _cellShown(cell) {
        return ConfigRows.isRowActive({ "activeWhen": cell.showWhen, "activeWhenAny": cell.showWhenAny }, _rawValueOf)
    }

    FactPanelController {
        id: controller
        // Reboot-required settings are marked on the page instead
        suppressRebootMessage: true
    }

    QGCPalette {
        id: qgcPal
    }

    QGCPopupDialogFactory {
        id: voltageDividerDialogFactory
        dialogComponent: voltageDividerDialogComponent
    }

    Component {
        id: voltageDividerDialogComponent

        APMCalcVoltageDividerDialog { }
    }

    QGCPopupDialogFactory {
        id: ampsPerVoltDialogFactory
        dialogComponent: ampsPerVoltDialogComponent
    }

    Component {
        id: ampsPerVoltDialogComponent

        APMCalcAmpsPerVoltDialog { }
    }

    Component {
        id: pageComponent

        ColumnLayout {
            width: Math.max(availableWidth, implicitWidth)
            spacing: _margins

            ConfigRowsPanel {
                ConfigRowsFilterBar {
                    objectName: rowsPage.objectNamePrefix + "_filter"
                    visible: rowsPage.showFilter
                    filterLabels: rowsPage.filterLabels
                    filterIndex: rowsPage.showActiveOnly ? 1 : 0
                    summary: rowsPage.showActiveOnly ?
                                 rowsPage.filteredSummary.arg(rowsPage._shownCount).arg(rowsPage._availableCount) :
                                 rowsPage.allSummary.arg(rowsPage._availableCount)
                    onFilterActivated: (index) => { rowsPage.showActiveOnly = index === 1 }
                }

                ConfigSeverityLegend {
                    visible: rowsPage.showSeverityLegend
                    entries: [
                        { "severity": "warning", "text": qsTr("Warning") },
                        { "severity": "hold", "text": qsTr("Hold") },
                        { "severity": "fallback", "text": qsTr("Mode fallback") },
                        { "severity": "return", "text": qsTr("Return") },
                        { "severity": "land", "text": qsTr("Land / Surface") },
                        { "severity": "terminate", "text": qsTr("Terminate / Disarm") }
                    ]
                }

                ConfigNote {
                    // A wrapped label reports its unwrapped width as its implicit width, which would widen the page
                    Layout.preferredWidth: 0
                    text: rowsPage.pageNote
                    visible: rowsPage.pageNote !== ""
                }

                ConfigRowGroups {
                    model: rowsPage._groups
                    groupShown: rowsPage._groupShown
                    objectNamePrefix: rowsPage.objectNamePrefix

                    rowDelegate: ConfigRow {
                        id: rowLayout
                        objectName: rowsPage.objectNamePrefix + "_row_" + row.id
                        title: row.title
                        params: row.params
                        active: rowsPage._rowActive(row)
                        showSeparator: rowsPage._hasShownRowAbove(row)
                        visible: rowsPage._rowShown(row)

                        required property var modelData

                        readonly property var row: modelData

                        QGCChip {
                            text: qsTr("Warning only")
                            visible: rowLayout.row.warnOnly
                        }

                        ConfigNote {
                            text: rowLayout.row.description !== undefined ? rowLayout.row.description : ""
                        }

                        cellsData: Repeater {
                            model: rowLayout.row.cells

                            ConfigParamCell {
                                id: paramCell
                                cell: modelData
                                factFor: rowsPage._fact
                                initialValues: rowsPage._initialValues
                                objectNamePrefix: rowsPage.objectNamePrefix
                                enumLeading: modelData.severity !== undefined ? severityDotComponent : null
                                enumChoices: modelData.baudRate === true && paramCell.fact ?
                                                 SerialBaud.baudChoices(paramCell.fact.enumStrings, paramCell.fact.enumValues, paramCell.fact.rawValue) : null
                                numberTrailing: modelData.calc !== undefined ? calcButtonComponent : null
                                visible: rowsPage._cellShown(modelData)

                                required property var modelData

                                Component {
                                    id: severityDotComponent

                                    ConfigSeverityDot {
                                        severity: ConfigRows.actionSeverity(paramCell.modelData, paramCell.fact ? paramCell.fact.rawValue : undefined)
                                    }
                                }

                                Component {
                                    id: calcButtonComponent

                                    QGCButton {
                                        objectName: rowsPage.objectNamePrefix + "_calc_" + paramCell.modelData.param
                                        text: qsTr("Calculate")
                                        // Calculating scales the current value, so it needs telemetry and a set value
                                        enabled: rowsPage._hasBatteryTelemetry(rowLayout.row.batteryIndex) &&
                                                 paramCell.fact !== null && paramCell.fact.rawValue > 0
                                        onClicked: {
                                            const factory = paramCell.modelData.calc === "voltageDivider" ?
                                                              voltageDividerDialogFactory : ampsPerVoltDialogFactory
                                            factory.open({ "batteryIndex": rowLayout.row.batteryIndex })
                                        }
                                    }
                                }

                                extraData: [
                                    RowLayout {
                                        spacing: ScreenTools.defaultFontPixelWidth
                                        visible: paramCell.modelData.fixed !== undefined

                                        ConfigSeverityDot {
                                            severity: ConfigRows.actionSeverity(paramCell.modelData)
                                            visible: paramCell.modelData.severity !== undefined
                                        }

                                        QGCLabel {
                                            text: paramCell.modelData.fixed !== undefined ? paramCell.modelData.fixed : ""
                                        }
                                    },
                                    ConfigNote {
                                        Layout.preferredWidth:  Math.min(implicitWidth, ScreenTools.defaultFontPixelWidth * 20)
                                        text:                   qsTr("ArduPilot uses this value as the exact baud rate.")
                                        visible:                paramCell.modelData.baudRate === true && paramCell.fact !== null &&
                                                                SerialBaud.isUnlistedDirectBaud(paramCell.fact.enumValues, paramCell.fact.rawValue)
                                    },
                                    Loader {
                                        active:     paramCell.modelData.autoTuneSwitch === true
                                        visible:    active

                                        sourceComponent: APMAutoTuneChannelSelector {
                                            objectName: rowsPage.objectNamePrefix + "_autoTuneSwitch"
                                            controller: rowsPage.factController
                                        }
                                    }
                                ]
                            }
                        }
                    }
                }
            }

            Loader {
                Layout.fillWidth: true
                sourceComponent: rowsPage.footerComponent
                visible: item !== null
            }
        }
    }
}
