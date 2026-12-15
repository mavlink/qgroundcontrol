import QGroundControl
import QGroundControl.AutoPilotPlugins.Common
import QGroundControl.Controls
import QtQuick
import QtQuick.Layouts

import "../Common/ConfigRows.js" as ConfigRows
import "BetaflightSafetyRows.js" as SafetyRows

SetupPage {
    id: safetyPage

    property bool _showActiveOnly: false
    readonly property var _initialValues: Object.create(null)

    readonly property var _allRows: SafetyRows.safetyRows()
    readonly property var _rows: ConfigRows.visibleRows(
        _allRows,
        {},
        function (name) { return controller.parameterExists(-1, name) })
    readonly property var _groups: ConfigRows.groupRows(_rows)
    readonly property int _shownCount: {
        let count = 0
        for (const row of _rows) {
            if (_rowActive(row)) {
                count++
            }
        }
        return count
    }

    function _fact(name) {
        return controller.getParameterFact(-1, name, false)
    }

    function _rowActive(row) {
        return ConfigRows.isRowActive(row, function (name) {
            const fact = _fact(name)
            return fact ? fact.rawValue : undefined
        })
    }

    function _rowShown(row) {
        return !_showActiveOnly || _rowActive(row)
    }

    function _groupShown(group) {
        return group.rows.some(row => _rowShown(row))
    }

    pageComponent: safetyPageComponent

    FactPanelController {
        id: controller

        suppressRebootMessage: true
    }

    QGCPalette {
        id: qgcPal
    }

    component SeverityDot: Rectangle {
        property string severity: "none"

        implicitWidth: ScreenTools.defaultFontPixelHeight * 0.5
        implicitHeight: implicitWidth
        radius: ScreenTools.defaultBorderRadius / 2
        color: {
            switch (severity) {
            case "warning": return dotPal.colorYellow
            case "return": return dotPal.accent
            case "land": return dotPal.colorOrange
            default: return dotPal.textSecondary
            }
        }

        QGCPalette {
            id: dotPal
        }
    }

    Component {
        id: safetyPageComponent

        ColumnLayout {
            spacing: _margins
            width: Math.max(availableWidth, implicitWidth)

            ConfigRowsPanel {
                ConfigRowsFilterBar {
                    objectName: "betaflight_safety_filter"
                    filterLabels: [qsTr("All Safety Settings"), qsTr("Active")]
                    filterIndex: safetyPage._showActiveOnly ? 1 : 0
                    summary: safetyPage._showActiveOnly ?
                                 qsTr("Showing %1 of %2 settings.").arg(safetyPage._shownCount).arg(safetyPage._rows.length) :
                                 qsTr("Showing all %1 settings.").arg(safetyPage._rows.length)
                    onFilterActivated: (index) => { safetyPage._showActiveOnly = index === 1 }
                }

                RowLayout {
                    spacing: ScreenTools.defaultFontPixelWidth * 2

                    Repeater {
                        model: [
                            { "severity": "warning", "text": qsTr("Warning") },
                            { "severity": "return", "text": qsTr("Return") },
                            { "severity": "land", "text": qsTr("Land") }
                        ]

                        RowLayout {
                            spacing: ScreenTools.defaultFontPixelWidth / 2

                            required property var modelData

                            SeverityDot {
                                severity: modelData.severity
                            }

                            QGCLabel {
                                text: modelData.text
                                font.pointSize: ScreenTools.smallFontPointSize
                                color: qgcPal.textSecondary
                            }
                        }
                    }
                }

                ConfigRowGroups {
                    groupShown: safetyPage._groupShown
                    model: safetyPage._groups
                    objectNamePrefix: "betaflight_safety"

                    rowDelegate: ConfigRow {
                        id: rowLayout

                        required property int index
                        required property var modelData
                        readonly property var row: modelData

                        active: safetyPage._rowActive(row)
                        objectName: "betaflight_safety_row_" + row.id
                        params: row.params
                        showSeparator: index > 0
                        title: row.title
                        visible: safetyPage._rowShown(row)

                        cellsData: Repeater {
                            model: rowLayout.row.cells

                            ConfigParamCell {
                                id: paramCell
                                required property var modelData

                                cell: modelData
                                factFor: safetyPage._fact
                                initialValues: safetyPage._initialValues
                                objectNamePrefix: "betaflight_safety"
                                enumLeading: modelData.severity !== undefined ? severityDotComponent : null

                                Component {
                                    id: severityDotComponent

                                    SeverityDot {
                                        severity: ConfigRows.actionSeverity(
                                                      paramCell.modelData,
                                                      paramCell.fact ? paramCell.fact.rawValue : undefined)
                                    }
                                }
                            }
                        }

                        ConfigNote {
                            text: rowLayout.row.description
                        }
                    }
                }
            }
        }
    }
}
