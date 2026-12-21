pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

ColumnLayout {
    id: root

    required property RTKSettings settings
    readonly property bool pending: visible && ecef.dirty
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
        onDirtyChanged: root._rejected = false
    }

    GPSFactTextField {
        objectName: "rtkFixedBaseEcefX"
        fact: ecef.x
    }
    GPSFactTextField {
        objectName: "rtkFixedBaseEcefY"
        fact: ecef.y
    }
    GPSFactTextField {
        objectName: "rtkFixedBaseEcefZ"
        fact: ecef.z
    }

    GPSNoteLabel {
        visible: root.pending
        warning: root._rejected
        text: root._rejected ? qsTr("Could not apply this position. Check that X, Y and Z specify a point near the Earth's surface in meters.")
                             : qsTr("Apply all three coordinates together or reset to the saved position.")
    }
    RowLayout {
        QGCButton {
            objectName: "rtkEcefApply"
            Layout.fillWidth: true
            text: qsTr("Apply")
            enabled: root.pending
            onClicked: root._rejected = !ecef.apply()
        }
        QGCButton {
            objectName: "rtkEcefReset"
            Layout.fillWidth: true
            text: qsTr("Reset")
            enabled: root.pending
            onClicked: ecef.reset()
        }
    }
}
