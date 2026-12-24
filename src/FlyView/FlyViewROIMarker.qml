import QtQuick
import QtQuick.Layouts
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GeoMap

/// The vehicle's Region Of Interest on the map. A click offers to cancel the ROI or edit its position.
GeoMapMissionLabel {
    id: root

    property Vehicle vehicle: QGroundControl.multiVehicleManager.activeVehicle
    property real homeTerrainBias: 0    ///< See GeoMapWaypointItem.homeTerrainBias

    // The vehicle reports the ROI center as lat/lon only; the commanded
    // height lives in roiRelativeAltitudeMeters (relative to home).
    // Render at that height, DEM bias-corrected like the mission markers.
    property var _roiCenter: QtPositioning.coordinate()

    // Picked coordinates carry altitude 0 (worldToGeo), so isNaN(altitude)
    // cannot detect the missing-composition case; ground-clamp on this
    readonly property bool _haveComposedAltitude: _roiCenter.isValid && root.vehicle
                                                  && root.vehicle.homePosition.isValid
                                                  && !isNaN(root.vehicle.homePosition.altitude)

    visible: root.vehicle && root.vehicle.isROIEnabled
    checked: true
    label: qsTr("ROI here", "Make this a Region Of Interest")
    // Takes clicks like a marker, so a drag that starts on it still pans the map
    pickable: true

    // Re-check the vehicle here: _haveComposedAltitude can be stale-true
    // during binding re-evaluation when the active vehicle goes null
    coordinate: (_haveComposedAltitude && root.vehicle)
                ? QtPositioning.coordinate(_roiCenter.latitude, _roiCenter.longitude,
                                           root.vehicle.homePosition.altitude
                                           + root.vehicle.roiRelativeAltitudeMeters
                                           + root.homeTerrainBias)
                : _roiCenter
    altitudeMode: _haveComposedAltitude ? GeoMapItem.Absolute : GeoMapItem.ClampToGround

    onClicked: {
        const windowPosition = mapToItem(globals.parent, width / 2, height / 2)
        const dropPanel = roiEditDropPanelComponent.createObject(mainWindow, { clickRect: Qt.rect(windowPosition.x, windowPosition.y, 0, 0) })
        dropPanel.open()
    }

    QGCPopupDialogFactory {
        id: roiEditPositionDialogFactory

        dialogComponent: roiEditPositionDialogComponent
    }

    Component {
        id: roiEditPositionDialogComponent

        EditPositionDialog {
            // Edit the raw reported center, not the composed display coordinate:
            // that binding recomputes on home/terrain-bias updates, which would
            // fire onCoordinateChanged and re-command the ROI while editing
            title: qsTr("Edit ROI Position")
            coordinate: root._roiCenter

            readonly property var _vehicle: root.vehicle
            property var _openedForVehicle: null

            Component.onCompleted: _openedForVehicle = _vehicle

            // The ROI belongs to the vehicle the dialog was opened for; close
            // if the marker's vehicle goes away or changes
            on_VehicleChanged: close()

            onCoordinateChanged: {
                // Guards the init-time change and the vehicle-switch race, where
                // the rebound coordinate could command the new vehicle with the
                // old vehicle's ROI before the close() handler runs
                if (!_openedForVehicle || (_vehicle !== _openedForVehicle)) {
                    return
                }
                root._roiCenter = coordinate
                _openedForVehicle.guidedModeROI(coordinate, _openedForVehicle.roiRelativeAltitudeMeters)
            }
        }
    }

    Component {
        id: roiEditDropPanelComponent

        DropPanel {
            id: roiEditDropPanel

            readonly property var _vehicle: root.vehicle

            // The ROI belongs to the vehicle the panel was opened for; close
            // if the marker's vehicle goes away or changes
            on_VehicleChanged: close()

            onClosed: destroy()

            sourceComponent: Component {
                ColumnLayout {
                    spacing: ScreenTools.defaultFontPixelWidth / 2

                    QGCButton {
                        Layout.fillWidth: true
                        text: qsTr("Cancel ROI")
                        onClicked: {
                            root.vehicle.stopGuidedModeROI()
                            roiEditDropPanel.close()
                        }
                    }

                    QGCButton {
                        Layout.fillWidth: true
                        text: qsTr("Edit Position")
                        onClicked: {
                            roiEditPositionDialogFactory.open()
                            roiEditDropPanel.close()
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: root.vehicle
        function onRoiCoordChanged(centerCoord) {
            root._roiCenter = centerCoord
        }
    }
}
