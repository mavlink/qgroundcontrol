pragma ComponentBehavior: Bound

import QtQuick
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlightMap
import QGroundControl.GeoMap

/// Map visuals of a QGCMapPolyline: the line drawn on the
/// terrain and, while interactive, vertex drag handles and a split handle on
/// each segment to insert a vertex. Clicking a vertex opens its menu; segment
/// lengths show while a vertex is dragged. With a mapView, an interactive
/// polyline also gets the polyline tools toolbar: start over with a line in
/// view, trace by clicking the map, or load a KML/SHP file.
Item {
    id: root

    property var scene
    property var surfaceModel
    property var mapPolyline                ///< QGCMapPolyline object
    property bool interactive: mapPolyline ? mapPolyline.interactive : false
    property color lineColor: QGroundControl.globalPalette.mapMissionTrajectory
    property real lineWidth: 3
    property real node3DOpacity: 1          ///< Dimming of the draped line, see GeoMapItem.node3DOpacity
    property var mapView                    ///< GeoMapView hosting the toolbar and trace clicks; no tools without it

    /// A vertex is being dragged
    readonly property bool dragging: _vertexBeingDragged

    readonly property bool _dragging: mapPolyline ? mapPolyline.vertexDrag : false
    // While dragging the polyline only notifies dragPath
    readonly property var _path: mapPolyline ? (_dragging ? mapPolyline.dragPath : mapPolyline.path) : []
    property bool _vertexBeingDragged: false
    readonly property bool _traceMode: mapPolyline ? mapPolyline.traceMode : false
    property var _savedVertices: []

    function _popupMenu(vertexIndex) {
        menu.vertexIndex = vertexIndex
        menu.popup()
    }

    function _replaceVertices(vertices) {
        mapPolyline.beginReset()
        mapPolyline.clear()
        mapPolyline.appendVertices(vertices)
        mapPolyline.endReset()
    }

    /// Starts over with a line down the middle of the ground in view
    function _resetPolyline() {
        const bounds = MapViewportTools.groundBounds(mapView)
        if (!bounds) {
            return
        }
        const center = QtPositioning.rectangle(QtPositioning.coordinate(bounds.north, bounds.west),
                                               QtPositioning.coordinate(bounds.south, bounds.east)).center
        const quarter = (bounds.north - bounds.south) / 4
        _replaceVertices([ QtPositioning.coordinate(center.latitude + quarter, center.longitude),
                           QtPositioning.coordinate(center.latitude - quarter, center.longitude) ])
    }

    function _toggleTrace() {
        if (_traceMode) {
            if (mapPolyline.count < 2) {
                _replaceVertices(_savedVertices)
            }
            mapPolyline.traceMode = false
        } else {
            _savedVertices = []
            for (let i = 0; i < mapPolyline.count; i++) {
                _savedVertices.push(mapPolyline.vertexCoordinate(i))
            }
            mapPolyline.traceMode = true
            mapPolyline.clear()
        }
    }

    // Tracing ends with the editing
    onInteractiveChanged: {
        if (!interactive && mapPolyline && mapPolyline.traceMode) {
            _toggleTrace()
        }
    }
    Component.onDestruction: {
        if (mapPolyline) {
            mapPolyline.traceMode = false
        }
    }

    GeoMapPolyline {
        scene: root.scene
        surfaceModel: root.surfaceModel
        coordinates: root._path
        strokeColor: root._dragging ? "orange" : root.lineColor
        strokeWidth: root.lineWidth
        node3DOpacity: root.node3DOpacity
    }

    Repeater {
        model: (root.interactive && !root._dragging) ? root._path.slice(0, -1) : []

        GeoMapSplitHandle {
            objectName: "geoMapPolylineSplitHandle"

            required property var modelData
            required property int index

            scene: root.scene
            surfaceModel: root.surfaceModel
            fromCoordinate: modelData
            // The vertex after this one, while the path shrinks under the model
            toCoordinate: (index + 1) < root._path.length ? root._path[index + 1] : modelData

            onClicked: root.mapPolyline.splitSegment(index)
        }
    }

    Repeater {
        model: root._vertexBeingDragged ? root._path.slice(0, -1) : []

        GeoMapSegmentLengthLabel {
            objectName: "geoMapPolylineSegmentLength"

            required property var modelData
            required property int index

            scene: root.scene
            surfaceModel: root.surfaceModel
            fromCoordinate: modelData
            toCoordinate: (index + 1) < root._path.length ? root._path[index + 1] : modelData
        }
    }

    Repeater {
        model: (root.mapPolyline && root.interactive) ? root.mapPolyline.pathModel : undefined

        GeoMapDragHandle {
            objectName: "geoMapPolylineVertexHandle"

            required property var object
            required property int index

            scene: root.scene
            surfaceModel: root.surfaceModel
            coordinate: object.coordinate

            onDragStarted: {
                root._vertexBeingDragged = true
                root.mapPolyline.vertexDrag = true
            }
            onClicked: root._popupMenu(index)
            onDragged: (coordinate) => root.mapPolyline.adjustVertex(index, QtPositioning.coordinate(coordinate.latitude, coordinate.longitude))
            onDragFinished: {
                root._vertexBeingDragged = false
                root.mapPolyline.vertexDrag = false
            }
        }
    }

    Connections {
        target: root.mapView
        enabled: root.interactive && root._traceMode

        function onMapClicked(position) {
            const coordinate = root.mapView.toCoordinate(position, false /* clipToViewPort */)
            if (coordinate.isValid) {
                root.mapPolyline.appendVertex(coordinate)
            }
        }
    }

    Binding {
        target: root.mapView
        property: "tracing"
        value: true
        when: !!root.mapView && root.interactive && root._traceMode
        // Back to false when the trace ends
        restoreMode: Binding.RestoreBindingOrValue
    }

    // The mission item loads asynchronously. Create its buttons together once the map has attached the editor.
    Loader {
        active: root.interactive && !!root.mapView

        sourceComponent: GeoMapEditToolbar {
            objectName: "geoMapPolylineToolbar"
            mapView: root.mapView

            QGCButton {
                objectName: "geoMapPolylineBasic"
                text: qsTr("Basic")
                visible: !root._traceMode
                onClicked: root._resetPolyline()
            }

            QGCButton {
                objectName: "geoMapPolylineTrace"
                text: root._traceMode ? qsTr("Done Tracing") : qsTr("Trace")
                onClicked: root._toggleTrace()
            }

            QGCButton {
                objectName: "geoMapPolylineLoadFile"
                text: qsTr("Load KML/SHP...")
                visible: !root._traceMode
                onClicked: kmlOrSHPLoadDialog.openForLoad()
            }

            QGCLabel {
                text: root._traceMode ? qsTr("Click in the map to add vertices. Click 'Done Tracing' when finished.")
                                      : qsTr("Polyline Tools")
            }
        }
    }

    KMLOrSHPFileDialog {
        id: kmlOrSHPLoadDialog
        title: qsTr("Select Polyline File")

        onAcceptedForLoad: (file) => {
            if (root.mapPolyline.loadKMLOrSHPFile(file)) {
                root.mapView.setVisibleRegion(QtPositioning.rectangle(root.mapPolyline.path))
            }
            close()
        }
    }

    QGCMenu {
        id: menu
        objectName: "geoMapPolylineMenu"

        property int vertexIndex: -1

        QGCMenuItem {
            objectName: "geoMapPolylineRemoveVertex"
            text: qsTr("Remove vertex")
            visible: !!root.mapPolyline && root.mapPolyline.count > 2
            onTriggered: root.mapPolyline.removeVertex(menu.vertexIndex)
        }

        QGCMenuItem {
            objectName: "geoMapPolylineEditPosition"
            text: qsTr("Edit position...")
            onTriggered: {
                // The dialog starts at the position instead of binding to it: it writes the position back
                editVertexPositionDialogFactory.open({ vertexIndex: menu.vertexIndex,
                                                       coordinate: root.mapPolyline.vertexCoordinate(menu.vertexIndex) })
            }
        }
    }

    QGCPopupDialogFactory {
        id: editVertexPositionDialogFactory

        dialogComponent: editVertexPositionDialog
    }

    Component {
        id: editVertexPositionDialog

        EditPositionDialog {
            objectName: "geoMapPolylineVertexPositionDialog"
            title: qsTr("Edit Vertex Position")

            // Set with the coordinate when the dialog opens, which writes to this vertex
            required property int vertexIndex

            onCoordinateChanged: root.mapPolyline.adjustVertex(vertexIndex, coordinate)
        }
    }
}
