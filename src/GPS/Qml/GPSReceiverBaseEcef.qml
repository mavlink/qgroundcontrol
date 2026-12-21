pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

ColumnLayout {
    id: root

    required property RTKSettings settings
    readonly property bool pending: visible && (ecef.dirty || _invalid)
    readonly property bool _invalid: xAxis.invalid || yAxis.invalid || zAxis.invalid
    readonly property bool _canApply: pending && !_invalid && ecef.hasPreview
    property bool _rejected: false

    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 2
    onVisibleChanged: {
        if (!visible) {
            ecef.reset()
        }
    }

    GPSFixedBaseEcef {
        id: ecef
        settings: root.settings
        onPreviewChanged: root._rejected = false
    }

    // Keep the user's exact text while typing. Reformatting the axis on each key would move the cursor.
    component AxisField: GPSFactField {
        id: axis

        property var draft
        readonly property bool invalid: draft !== undefined && fact.validate(draft, false) !== ""

        QGCTextField {
            objectName: axis.objectName + "Input"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            numericValuesOnly: true
            text: axis.draft ?? axis.fact.valueString
            onTextEdited: {
                axis.draft = text
                if (!axis.invalid) {
                    axis.fact.value = text
                }
            }
            onEditingFinished: {
                if (!axis.invalid) {
                    axis.draft = undefined
                }
            }
        }
        Connections {
            target: ecef
            function onAxesReset() { axis.draft = undefined }
        }
    }

    AxisField {
        id: xAxis
        objectName: "rtkFixedBaseEcefX"
        fact: ecef.x
    }
    AxisField {
        id: yAxis
        objectName: "rtkFixedBaseEcefY"
        fact: ecef.y
    }
    AxisField {
        id: zAxis
        objectName: "rtkFixedBaseEcefZ"
        fact: ecef.z
    }

    GPSBasePositionPreview {
        objectName: "rtkEcefPreview"
        visible: root._canApply
        site: ecef.preview
    }
    GPSNoteLabel {
        objectName: "rtkEcefNotice"
        visible: root.pending
        warning: !root._canApply || root._rejected
        text: !root._canApply ? qsTr("Check that X, Y and Z specify a point near the Earth's surface in meters.")
              : root._rejected ? qsTr("Could not apply this position. Check the coordinates and accuracy.")
                               : qsTr("Apply all three coordinates together or reset to the saved position.")
    }
    RowLayout {
        QGCButton {
            objectName: "rtkEcefApply"
            Layout.fillWidth: true
            text: qsTr("Apply")
            enabled: root._canApply
            focusPolicy: Qt.StrongFocus
            onClicked: root._rejected = !ecef.apply()
        }
        QGCButton {
            objectName: "rtkEcefReset"
            Layout.fillWidth: true
            text: qsTr("Reset")
            enabled: root.pending
            focusPolicy: Qt.StrongFocus
            onClicked: ecef.reset()
        }
    }
}
