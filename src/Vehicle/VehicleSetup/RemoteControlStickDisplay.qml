import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Transmitter mode and throttle options, with the stick positions to follow while calibrating
ColumnLayout {
    id: root
    spacing: _margins

    required property var controller

    property real _margins: ScreenTools.defaultFontPixelHeight / 2

    /// One stick of the transmitter. Positions are -1 to 1 from the center, up and right are positive.
    component StickCircle: Rectangle {
        id: stickCircle
        implicitWidth: ScreenTools.defaultFontPixelHeight * 5
        implicitHeight: implicitWidth
        radius: implicitWidth / 2
        border.color: stickColor
        border.width: 1

        required property real horizontalPosition
        required property real verticalPosition
        required property color stickColor

        readonly property real _stickTravel: width / 2 - ScreenTools.defaultFontPixelHeight * 0.625

        Rectangle {
            x: (parent.width - width) / 2 + stickCircle._stickTravel * stickCircle.horizontalPosition
            y: (parent.height - height) / 2 - stickCircle._stickTravel * stickCircle.verticalPosition
            width: ScreenTools.defaultFontPixelHeight
            height: width
            radius: width / 2
            color: stickCircle.stickColor
        }
    }

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    RowLayout {
        spacing: ScreenTools.defaultFontPixelWidth * 2

        QGCComboBox {
            id: transmitterModeComboBox
            model: [ qsTr("Mode 1"), qsTr("Mode 2"), qsTr("Mode 3"), qsTr("Mode 4") ]
            enabled: !controller.calibrating

            onActivated: (index) => controller.transmitterMode = index + 1

            Component.onCompleted: currentIndex = controller.transmitterMode - 1
        }

        QGCCheckBox {
            id: centeredThrottleCheckBox
            text: qsTr("Centered Throttle")
            checked: controller.centeredThrottle
            enabled: !controller.calibrating

            onClicked: controller.centeredThrottle = checked
        }
    }

    RowLayout {
        id: stickDisplayRow
        Layout.alignment: Qt.AlignHCenter
        spacing: root._margins * 2

        property color stickColor: controller.calibrating ? stickPal.accent : stickPal.textPrimary

        QGCPalette { id: stickPal; colorGroupEnabled: controller.calibrating }

        StickCircle {
            horizontalPosition: controller.stickDisplayPositions[0]
            verticalPosition: controller.stickDisplayPositions[1]
            stickColor: stickDisplayRow.stickColor
            color: qgcPal.window
        }

        StickCircle {
            horizontalPosition: controller.stickDisplayPositions[2]
            verticalPosition: controller.stickDisplayPositions[3]
            stickColor: stickDisplayRow.stickColor
            color: qgcPal.window
            visible: !controller.singleStickDisplay
        }
    }
}
