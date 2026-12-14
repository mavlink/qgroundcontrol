pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The receiver decides when a survey is complete, even when both bars are full.
ColumnLayout {
    id: root

    required property GPSReceiver receiver
    property bool collapsePosition: false
    readonly property GPSReceiverFactGroup _facts: receiver.facts
    readonly property geoCoordinate _position: _facts.surveyPosition
    readonly property bool _showPosition: _position.isValid && (!collapsePosition || showPosition.checked)
    readonly property gpsReceiverPresentation _presentation: receiver.activePresentation
    // Other families report only the end of averaging. QGC counts the elapsed time for them.
    readonly property bool _measured: _presentation.acceptedObservationTime || _facts.targetAccuracy.value > 0

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 4

    QGCPalette { id: surveyPalette; colorGroupEnabled: root.enabled }

    function _durationText(seconds: real): string {
        if (seconds < 60) {
            return qsTr("%1s").arg(seconds)
        }
        const minutes = Math.floor(seconds / 60)
        const remainder = String(seconds % 60).padStart(2, "0")
        if (minutes < 60) {
            return qsTr("%1m %2s").arg(minutes).arg(remainder)
        }
        return qsTr("%1h %2m %3s").arg(Math.floor(minutes / 60)).arg(String(minutes % 60).padStart(2, "0")).arg(remainder)
    }

    component SurveyRow: GridLayout {
        property alias label: title.text
        property alias labelText: reading.text

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        columns: width >= title.implicitWidth + columnSpacing + reading.implicitWidth ? 2 : 1
        rowSpacing: 0

        GPSNoteLabel {
            id: title
            Layout.preferredWidth: implicitWidth
        }

        GPSNoteLabel {
            id: reading
            Layout.preferredWidth: implicitWidth
            horizontalAlignment: Text.AlignRight
        }
    }

    component ProgressRow: SurveyRow {
        required property Fact current
        required property Fact target
        readonly property bool hasTarget: root._facts.active.value && target.value > 0
    }

    component SurveyBar: ProgressBar {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        // Qt Quick's Basic style uses these roles for the fill and track.
        palette.dark: surveyPalette.accent
        palette.midlight: surveyPalette.borderSubtle
    }

    ProgressRow {
        id: duration
        objectName: "rtkSurveyDuration"
        current: root._facts.currentDuration
        target: root._facts.targetDuration
        visible: root._presentation.reportsSurveyDuration
        label: root._presentation.acceptedObservationTime ? qsTr("Accepted observation time")
               : root._measured ? qsTr("Duration") : qsTr("Averaging")
        labelText: {
            const elapsed = root._durationText(current.value)
            if (!hasTarget) {
                return elapsed
            }
            if (current.value < target.value) {
                return qsTr("%1 of %2").arg(elapsed).arg(root._durationText(target.value))
            }
            // Elapsed averaging time alone cannot confirm how much the receiver has averaged.
            return root._measured ? qsTr("%1 · minimum met").arg(elapsed)
                                  : qsTr("%1 (target %2)").arg(elapsed).arg(root._durationText(target.value))
        }
    }

    SurveyBar {
        objectName: "rtkSurveyDurationProgress"
        Accessible.name: duration.label
        visible: duration.visible && duration.hasTarget && root._measured
        value: visible ? Math.min(1, duration.current.value / duration.target.value) : 0
    }

    ProgressRow {
        id: accuracy
        objectName: "rtkSurveyAccuracy"
        current: root._facts.currentAccuracy
        target: root._facts.targetAccuracy
        visible: Number.isFinite(current.value) && current.value >= 0
        label: root._facts.valid.value && !root._facts.active.value ? qsTr("Accuracy") : qsTr("Current Accuracy")
        labelText: {
            if (!hasTarget) {
                return current.valueString + " " + current.units
            }
            // Two decimals can hide a real difference at the receiver's 0.1 mm resolution.
            const close = current.valueString === target.valueString && current.value.toFixed(4) !== target.value.toFixed(4)
            return qsTr("%1 %2 (limit %3 %2)").arg(close ? current.value.toFixed(4) : current.valueString)
                                               .arg(current.units).arg(close ? target.value.toFixed(4) : target.valueString)
        }
    }

    SurveyBar {
        objectName: "rtkSurveyAccuracyProgress"
        Accessible.name: accuracy.label
        visible: accuracy.visible && accuracy.hasTarget
        // Smaller is better, including a reported accuracy of zero.
        value: !visible ? 0 : accuracy.current.value <= accuracy.target.value ? 1 : accuracy.target.value / accuracy.current.value
    }

    QGCCheckBox {
        id: showPosition
        objectName: "rtkShowSurveyPosition"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: qsTr("Show surveyed position")
        visible: root.collapsePosition && root._position.isValid
        onVisibleChanged: if (!visible) checked = false
    }

    SurveyRow {
        objectName: "rtkSurveyLatitude"
        visible: root._showPosition
        label: qsTr("Latitude")
        labelText: visible ? root._position.latitude.toFixed(9) : ""
    }

    SurveyRow {
        objectName: "rtkSurveyLongitude"
        visible: root._showPosition
        label: qsTr("Longitude")
        labelText: visible ? root._position.longitude.toFixed(9) : ""
    }

    SurveyRow {
        objectName: "rtkSurveyHeight"
        visible: root._showPosition && Number.isFinite(root._position.altitude)
        label: qsTr("Ellipsoid height (WGS84)")
        labelText: visible ? QGroundControl.unitsConversion.metersToAppSettingsVerticalDistanceUnitsString(root._position.altitude, 2) : ""
    }
}
