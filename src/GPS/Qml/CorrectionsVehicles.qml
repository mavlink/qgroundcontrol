pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

// Counts reflect link queueing. Only vehicle telemetry can tell us the fix.
ColumnLayout {
    id: root

    required property GPSCorrectionManager corrections
    required property QmlObjectListModel vehicles
    // The toolbar drawer already shows the active vehicle's GPS details.
    property Vehicle rtkShownElsewhere: null

    readonly property int _vehicleCount: root.vehicles ? root.vehicles.count : 0
    readonly property bool _queued: root.corrections.vehicleBytesSubmitted > 0

    // A value of GPS_RTK, labelled with its description, shown while the vehicle reports it.
    component RtkLabel: LabelledLabel {
        required property Fact fact

        Layout.fillWidth: true
        visible: !!fact && Number.isFinite(fact.value)
        label: fact ? fact.shortDescription : ""
        labelText: fact ? fact.valueString + (fact.units ? " " + fact.units : "") : ""
        labelTextFormat: Text.PlainText
    }

    spacing: ScreenTools.defaultFontPixelHeight / 4
    Layout.fillWidth: true
    visible: root._queued || root.corrections.incompleteFrames > 0 || root._vehicleCount > (root.rtkShownElsewhere ? 1 : 0)

    LabelledLabel {
        objectName: "correctionsQueuedToVehicles"
        Layout.fillWidth: true
        visible: root._queued
        label: qsTr("Queued to vehicle links")
        labelText: QGroundControl.bigSizeToString(root.corrections.vehicleBytesSubmitted)
        labelTextFormat: Text.PlainText
    }

    GPSWrappingRow {
        objectName: "correctionsLinkFrames"
        Layout.fillWidth: true
        visible: root.corrections.incompleteFrames > 0
        label: qsTr("Link frames")
        //: RTCM frames queued per vehicle link since startup. Incomplete includes rejected frames.
        labelText: qsTr("%1 complete, %2 incomplete").arg(root.corrections.completeFrames).arg(root.corrections.incompleteFrames)
    }

    Repeater {
        model: root.vehicles

        delegate: ColumnLayout {
            id: entry

            required property var object
            readonly property Vehicle vehicle: entry.object as Vehicle
            readonly property VehicleGPSFactGroup gps: entry.vehicle ? entry.vehicle.gps : null
            readonly property bool reportsGps: !!entry.gps && entry.gps.telemetryAvailable
            readonly property bool showsRtk: !!entry.gps && entry.vehicle !== root.rtkShownElsewhere

            Layout.fillWidth: true
            spacing: root.spacing
            visible: !!entry.vehicle && (root._vehicleCount > 1 || entry.vehicle !== root.rtkShownElsewhere)

            // The fix type's text is long, so it wraps where the panel is narrow.
            GPSWrappingRow {
                objectName: "correctionsVehicleFix"
                Layout.fillWidth: true
                label: root._vehicleCount > 1
                       //: %1 is the ID of a vehicle; the row shows the GPS fix that vehicle reports
                       ? qsTr("Vehicle %1 fix").arg(entry.vehicle ? entry.vehicle.id : 0)
                       : qsTr("Vehicle fix")
                //: The vehicle sends no GPS status
                labelText: entry.reportsGps ? entry.gps.lock.enumStringValue : qsTr("Not reported")
                labelWrapMode: Text.Wrap
            }

            RtkLabel {
                objectName: "correctionsVehicleBaseline"
                fact: entry.showsRtk ? entry.gps.rtkBaseline : null
            }

            RtkLabel {
                objectName: "correctionsVehicleCorrectionRate"
                fact: entry.showsRtk ? entry.gps.rtkRate : null
            }
        }
    }
}
