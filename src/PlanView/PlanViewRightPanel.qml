import QtQuick

import QGroundControl
import QGroundControl.Controls

Item {
    required property var editorMap
    required property var planMasterController

    signal editingLayerChangeRequested(int layer)

    id: root

    objectName: "planView_rightPanel"

    /// Width of the open/close button which hangs off the left edge of the panel
    readonly property real toggleWidth: panelOpenCloseButton.width

    property real _toolsMargin:       ScreenTools.defaultFontPixelWidth * 0.75

    function _openPanel() {
        root.anchors.left = undefined
        root.anchors.right = root.parent.right
    }

    function _closePanel() {
        root.anchors.right = undefined
        root.anchors.left = root.parent.right
    }

    PanelToggleTab {
        id:                     panelOpenCloseButton
        objectName:             "planView_rightPanelToggle"
        anchors.right:          parent.left
        anchors.verticalCenter: parent.verticalCenter
        // The panel has its tab pills at the top of this edge so the button sits at the bottom
        anchors.verticalCenterOffset: parent.height / 2 - height / 2 - _toolsMargin
        expanded:               root.anchors.right == root.parent.right

        onClicked: {
            if (expanded) {
                root._closePanel()
            } else {
                root._openPanel()
            }
        }
    }

    //-------------------------------------------------------
    // Right Panel Controls
    Item {
        anchors.fill: parent

        DeadMouseArea {
            anchors.fill:   parent
        }

        PlanPanel {
            id:                     planPanel
            anchors.fill:           parent
            editorMap:              root.editorMap
            planMasterController:   root.planMasterController
            onEditingLayerChangeRequested: (layer) => root.editingLayerChangeRequested(layer)
        }
    }

    /// Called when the user picks a mission item on the map
    function showItemInspector() {
        _openPanel()
        planPanel.showItemInspector()
    }

    function showBreachReturnPoint() {
        _openPanel()
        planPanel.showBreachReturnPoint()
    }

    function showFenceInspector() {
        _openPanel()
        planPanel.showFenceInspector()
    }
}
