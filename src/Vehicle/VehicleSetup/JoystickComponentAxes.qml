import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

ColumnLayout {
    id: root

    required property var joystick

    property var _rawValues: []
    property int _calibrationRevision: 0

    readonly property real _margins: ScreenTools.defaultFontPixelHeight / 2
    readonly property real _trimStep: 0.01

    function _setTrim(axis, trim) {
        joystick.setAxisTrim(axis, Math.round(trim / _trimStep) * _trimStep)
    }

    spacing: _margins

    QGCLabel {
        Layout.fillWidth: true
        Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 60
        wrapMode: Text.WordWrap
        text: joystick.axisCalibrationActive ?
                  qsTr("Move every axis through its full travel. Then release all axes (wheel centered, pedals " +
                       "released, sticks centered) and click Finish.") :
                  qsTr("Calibrate every axis at once, for wheels, pedals and other controllers that do not fit the " +
                       "stick calibration. Axes resting at one end of their travel, such as pedals, go from 0 to " +
                       "100%; the others go from -100% to 100%. Trim offsets an axis, for example to center the " +
                       "steering. Use the Mixing tab to send the axes to the vehicle.")
    }

    RowLayout {
        spacing: ScreenTools.defaultFontPixelWidth

        QGCButton {
            objectName: "joystickAxes_calibrate"
            text: qsTr("Calibrate Axes")
            visible: !joystick.axisCalibrationActive

            onClicked: joystick.startAxisCalibration()
        }

        QGCButton {
            objectName: "joystickAxes_finish"
            text: qsTr("Finish")
            visible: joystick.axisCalibrationActive

            onClicked: joystick.finishAxisCalibration()
        }

        QGCButton {
            objectName: "joystickAxes_cancel"
            text: qsTr("Cancel")
            visible: joystick.axisCalibrationActive

            onClicked: joystick.cancelAxisCalibration()
        }
    }

    Repeater {
        model: joystick.axisCount

        RowLayout {
            required property int index

            readonly property var _info: {
                root._calibrationRevision
                return root.joystick.axisCalibrationInfo(index)
            }

            spacing: ScreenTools.defaultFontPixelWidth

            QGCLabel {
                Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 10
                text: qsTr("Axis %1").arg(index)
            }

            QGCLabel {
                objectName: "joystickAxes_side_" + index
                Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 10
                text: _info.oneSided ? qsTr("One-sided") : qsTr("Two-sided")
            }

            QGCLabel {
                objectName: "joystickAxes_value_" + index
                Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 10
                horizontalAlignment: Text.AlignRight
                text: {
                    root._calibrationRevision
                    if (root.joystick.axisCalibrationActive) {
                        return root._rawValues.length > index ? root._rawValues[index] : ""
                    }
                    return qsTr("%1%").arg(Math.round(root.joystick.calibratedAxisValue(index, root._rawValues) * 100))
                }
            }

            QGCCheckBox {
                objectName: "joystickAxes_reverse_" + index
                text: qsTr("Reverse")
                checked: _info.reversed
                enabled: !root.joystick.axisCalibrationActive

                onClicked: root.joystick.setAxisReversed(index, checked)
            }

            QGCLabel { text: qsTr("Trim") }

            QGCButton {
                objectName: "joystickAxes_trimDown_" + index
                text: "-"
                enabled: !root.joystick.axisCalibrationActive

                onClicked: root._setTrim(index, _info.trim - root._trimStep)
            }

            QGCLabel {
                objectName: "joystickAxes_trim_" + index
                Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 6
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("%1%").arg(Math.round(_info.trim * 100))
            }

            QGCButton {
                objectName: "joystickAxes_trimUp_" + index
                text: "+"
                enabled: !root.joystick.axisCalibrationActive

                onClicked: root._setTrim(index, _info.trim + root._trimStep)
            }

            QGCButton {
                objectName: "joystickAxes_trimReset_" + index
                text: qsTr("Reset")
                enabled: !root.joystick.axisCalibrationActive && _info.trim !== 0

                onClicked: root.joystick.setAxisTrim(index, 0)
            }
        }
    }

    Connections {
        target: root.joystick

        function onRawChannelValuesChanged(channelValues) {
            root._rawValues = channelValues
        }

        function onAxisCalibrationChanged() {
            root._calibrationRevision++
        }
    }
}
