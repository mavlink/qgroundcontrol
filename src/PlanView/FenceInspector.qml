import QtQuick
import QtQuick.Layouts
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

/// Inspector of the selected fence or the breach return point
Item {
    id: root

    required property var page
    property bool drillIn: false

    signal backRequested

    readonly property string _kind:     page.selectedKind
    readonly property var   _fence:     page.selectedObject
    readonly property var   _controller: page.controller
    readonly property bool  _homeCentered: _kind === "circle" && _fence !== null && _fence.homeCentered === true
    readonly property bool  _isArea:       (_kind === "polygon" || _kind === "circle") && _fence !== null
    // Also shown on unsupported firmware for a fence that has actions, so they can be cleared
    readonly property bool  _showBreachActions: _isArea &&
                                                (_controller.breachActionsSupported || _fence.breachActions.length > 0)

    QGCPalette { id: qgcPal }

    Fact { id: emptyFact }

    ColumnLayout {
        anchors.fill:       parent
        anchors.margins:    ScreenTools.defaultFontPixelWidth / 2
        spacing:            ScreenTools.defaultFontPixelHeight * 0.5

        PlanInspectorHeader {
            Layout.fillWidth:   true
            namePrefix:         "planPanel_fenceInspector"
            drillIn:            root.drillIn
            deletable:          root._kind !== "breach"
            canStepPrevious:    root.page.selectedEntryIndex > 0
            canStepNext:        root.page.selectedEntryIndex >= 0 && root.page.selectedEntryIndex < root.page.entries.length - 1
            title: {
                switch (root._kind) {
                case "polygon":
                    return qsTr("Polygon %1").arg(root.page.selectedIndex + 1)
                case "circle":
                    return qsTr("Circle %1").arg(root.page.selectedIndex + 1)
                case "breach":
                    return qsTr("Breach return point")
                }
                return ""
            }

            onBackRequested:        root.backRequested()
            onPreviousRequested:    root.page.step(-1)
            onNextRequested:        root.page.step(1)
            onDeleteRequested: {
                if (mainWindow.allowViewSwitch()) {
                    root.page.deleteSelected()
                }
            }
        }

        QGCFlickable {
            id: flickable

            Layout.fillWidth:   true
            Layout.fillHeight:  true
            contentHeight:      bodyColumn.height
            clip:               true

            ColumnLayout {
                id: bodyColumn

                width:      flickable.width
                spacing:    ScreenTools.defaultFontPixelHeight * 0.5

                QGCRadioButtonBar {
                    objectName:     "planPanel_fenceInclusion"
                    model:          [ qsTr("Include"), qsTr("Exclude") ]
                    currentIndex:   root._fence && root._fence.inclusion ? 0 : 1
                    visible:        root._kind === "polygon" || root._kind === "circle"
                    enabled:        !root._homeCentered

                    onActivated: (index) => {
                        if (root._fence) {
                            root._fence.inclusion = index === 0
                        }
                    }
                }

                QGCCheckBox {
                    objectName: "planPanel_fenceHomeCentered"
                    text:       qsTr("Center on home")
                    checked:    root._homeCentered
                    // Unsupported firmware: an existing home circle can only be turned off
                    visible:    root._kind === "circle" && (root._controller.homeCircleSupported || root._homeCentered)

                    onClicked: {
                        if (root._fence) {
                            root._fence.homeCentered = checked
                        }
                        // The click replaced the binding, and this checkbox is reused for the next circle selected
                        checked = Qt.binding(() => root._homeCentered)
                    }
                }

                QGCLabel {
                    objectName:         "planPanel_fenceHint"
                    Layout.fillWidth:   true
                    visible:            root._kind === "polygon" || root._kind === "circle"
                    wrapMode:           Text.WordWrap
                    color:              qgcPal.textSecondary
                    font.pointSize:     ScreenTools.smallFontPointSize
                    text: {
                        if (root._kind === "polygon") {
                            return qsTr("Drag the vertices on the map to reshape the fence.")
                        }
                        if (root._homeCentered) {
                            return qsTr("The vehicle centers this fence on its home position.")
                        }
                        return qsTr("Drag the center on the map to move the fence.")
                    }
                }

                FenceBreachActionEditor {
                    Layout.fillWidth:   true
                    namePrefix:         "planPanel_fenceBreachAction"
                    fence:              root._isArea ? root._fence : null
                    controller:         root._controller
                    visible:            root._showBreachActions
                }

                Loader {
                    Layout.fillWidth:   true
                    active:             root._kind === "circle" && root._fence !== null

                    sourceComponent: LabelledFactTextField {
                        objectName: "planPanel_fenceRadius"
                        label:      qsTr("Radius")
                        // The selection can change to a fence without a radius before this field is torn down
                        fact:       root._fence && root._fence.radius ? root._fence.radius : emptyFact
                    }
                }

                QGCLabel {
                    Layout.fillWidth:   true
                    visible:            root._kind === "breach"
                    wrapMode:           Text.WordWrap
                    color:              qgcPal.textSecondary
                    font.pointSize:     ScreenTools.smallFontPointSize
                    text:               qsTr("Optional point the vehicle flies to after a fence breach, at the altitude of the FENCE_RET_ALT parameter.")
                }

                QGCButton {
                    objectName:         "planPanel_fenceBreachToggle"
                    Layout.fillWidth:   true
                    visible:            root._kind === "breach"
                    text:               root._controller.breachReturnPoint.isValid ? qsTr("Remove breach return point") : qsTr("Set at map center")

                    onClicked: {
                        if (!mainWindow.allowViewSwitch()) {
                            return
                        }
                        if (root._controller.breachReturnPoint.isValid) {
                            root._controller.breachReturnPoint = QtPositioning.coordinate()
                        } else {
                            root._controller.breachReturnPoint = root.page.editorMap.center
                        }
                    }
                }
            }
        }
    }
}
