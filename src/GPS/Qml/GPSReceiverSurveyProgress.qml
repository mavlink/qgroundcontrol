pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// The receiver decides when a survey is complete, even when both bars are full.
ColumnLayout {
    id: root

    required property GPSReceiver receiver
    readonly property GPSReceiverFactGroup _facts: receiver.facts
    readonly property gpsReceiverPresentation _presentation: receiver.activePresentation
    // Other families report only the end of averaging. QGC counts the elapsed time for them.
    readonly property bool _measured: _presentation.acceptedObservationTime || _facts.targetAccuracy.value > 0

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 4

    QGCPalette { id: surveyPalette; colorGroupEnabled: root.enabled }

    component SurveyRow: GridLayout {
        required property Fact current
        required property Fact target
        readonly property bool hasTarget: root._facts.active.value && target.value > 0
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

    component SurveyBar: ProgressBar {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        // Qt Quick's Basic style uses these roles for the fill and track.
        palette.dark: surveyPalette.accent
        palette.midlight: surveyPalette.borderSubtle
    }

    SurveyRow {
        id: duration
        objectName: "rtkSurveyDuration"
        current: root._facts.currentDuration
        target: root._facts.targetDuration
        visible: root._presentation.reportsSurveyDuration
        label: root._presentation.acceptedObservationTime ? qsTr("Accepted observation time")
               : root._measured ? qsTr("Duration") : qsTr("Averaging")
        labelText: hasTarget ? qsTr("%1 of %2 %3").arg(current.valueString).arg(target.valueString).arg(current.units)
                             : current.valueString + " " + current.units
    }

    SurveyBar {
        objectName: "rtkSurveyDurationProgress"
        Accessible.name: duration.label
        visible: duration.visible && duration.hasTarget && root._measured
        value: visible ? Math.min(1, duration.current.value / duration.target.value) : 0
    }

    SurveyRow {
        id: accuracy
        objectName: "rtkSurveyAccuracy"
        current: root._facts.currentAccuracy
        target: root._facts.targetAccuracy
        visible: Number.isFinite(current.value) && current.value >= 0
        label: root._facts.valid.value ? qsTr("Accuracy") : qsTr("Current Accuracy")
        labelText: hasTarget ? qsTr("%1 %2 (limit %3 %2)").arg(current.valueString).arg(current.units).arg(target.valueString)
                             : current.valueString + " " + current.units
    }

    SurveyBar {
        objectName: "rtkSurveyAccuracyProgress"
        Accessible.name: accuracy.label
        visible: accuracy.visible && accuracy.hasTarget
        // Smaller is better, including a reported accuracy of zero.
        value: !visible ? 0 : accuracy.current.value <= accuracy.target.value ? 1 : accuracy.target.value / accuracy.current.value
    }
}
