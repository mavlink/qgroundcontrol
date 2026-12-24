import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// The mission's markers. A click on one makes it the vehicle's current mission item, after confirmation; a click on
/// overlapping markers first offers a list to pick from.
Item {
    id: root

    required property GeoScene scene
    required property SurfacePatchModel surfaceModel
    property var missionController: null
    property real homeTerrainBias: 0    ///< See GeoMapWaypointItem.homeTerrainBias

    property var _missionItemSelectionPanel: null

    function _confirmSetWaypoint(sequenceNumber) {
        globals.guidedControllerFlyView.confirmAction(globals.guidedControllerFlyView.actionSetWaypoint,
                                                      Math.max(sequenceNumber, 1))
    }

    function _closeMissionItemSelectionPanel() {
        if (_missionItemSelectionPanel) {
            _missionItemSelectionPanel.close()
        }
    }

    GeoMapMissionItems {
        scene: root.scene
        surfaceModel: root.surfaceModel
        missionController: root.missionController
        homeTerrainBias: root.homeTerrainBias
        // Clicking a marker adjusts the vehicle's current mission item after confirmation
        onItemClicked: (item) => root._confirmSetWaypoint(item.sequenceNumber)
        onGroupClicked: (items, marker) => {
            root._closeMissionItemSelectionPanel()
            const topLeft = marker.mapToItem(globals.parent, 0, 0)
            root._missionItemSelectionPanel = missionItemSelectionPanelComponent.createObject(mainWindow, {
                clickRect: Qt.rect(topLeft.x, topLeft.y, marker.width, marker.height),
                groupItems: items
            })
            if (root._missionItemSelectionPanel) {
                root._missionItemSelectionPanel.open()
            }
        }
        onGroupsInvalidated: root._closeMissionItemSelectionPanel()
    }

    // The picker lists the old mission's items: close it when the mission is replaced
    Connections {
        target: root.missionController

        function onVisualItemsReset() { root._closeMissionItemSelectionPanel() }
    }

    Component {
        id: missionItemSelectionPanelComponent

        MissionItemSelectionPanel {
            id: missionItemSelectionPanel

            onItemSelected: (sequenceNumber) => root._confirmSetWaypoint(sequenceNumber)
            onClosed: {
                if (root._missionItemSelectionPanel === missionItemSelectionPanel) {
                    root._missionItemSelectionPanel = null
                }
                destroy()
            }
        }
    }
}
