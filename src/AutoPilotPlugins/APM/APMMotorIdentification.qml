import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Motor identification section of the ArduPilot Motors page: pulses each motor so the user can click where it is on
/// the frame diagram, then offers to fix a wrong motor order.
Column {
    id: root

    required property APMMotorIdentificationController controller
    /// true: the Motors page safety switch is on
    property bool motorsEnabled: false
    /// Throttle set on the Motors page
    property int throttlePercent: 0
    /// true: a motor test started from the Motors page buttons may still be running, which would spin a second motor
    property bool motorTestActive: false

    // The layout and the fix work from parameter values, which the vehicle only starts using after a reboot
    readonly property bool _rebootRequired: controller.vehicle ? controller.vehicle.rebootRequired : false
    readonly property bool _armed:          controller.vehicle ? controller.vehicle.armed : false
    readonly property real _positionSize:   ScreenTools.defaultFontPixelHeight * 3.5
    // Wide enough that the two closest positions are clear of each other
    readonly property real _diagramSize:    Math.max(ScreenTools.defaultFontPixelHeight * 16, _positionSize * (1 + 1.1 / Math.sin(controller.minPositionGap * Math.PI / 360)))

    /// ArduPilot names motors by their motor test order: A, B, C...
    function _motorName(motor) {
        const asciiA = 65
        return String.fromCharCode(asciiA + controller.motorTestNumber(motor) - 1)
    }

    function _statusText() {
        if (controller.running && !controller.motorPulsing) {
            return qsTr("Motor %1 is next.").arg(_motorName(controller.currentMotor))
        }
        if (controller.running) {
            return qsTr("Motor %1 is pulsing. Click the position on the diagram where the spinning motor is.").arg(_motorName(controller.currentMotor))
        }
        if (!controller.complete) {
            if (_rebootRequired) {
                return qsTr("Reboot the vehicle before identifying motors, so it is using the current settings.")
            }
            return qsTr("Enable motors and set the throttle, then click Identify Motors. Each motor pulses in turn so you can click where it is on the diagram.")
        }
        if (controller.orderCorrect) {
            return qsTr("All motors are in the expected positions.")
        }
        if (controller.remapChanges.length > 0) {
            return qsTr("Motors shown in red are not in the expected position. Apply the changes below to reassign the motor outputs to match where each motor is.")
        }
        return qsTr("Motors shown in red are not in the expected position. Check the frame class and type settings, and which flight controller output each motor is connected to.")
    }

    spacing: ScreenTools.defaultFontPixelHeight / 2

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    QGCLabel {
        text:           qsTr("Motor Identification")
        font.pointSize: ScreenTools.mediumFontPointSize
    }

    QGCLabel {
        width:      ScreenTools.defaultFontPixelHeight * 32
        wrapMode:   Text.WordWrap
        text:       root._statusText()
    }

    Row {
        spacing: ScreenTools.defaultFontPixelWidth * 2

        QGCButton {
            objectName: "motorIdentify_startButton"
            text:       qsTr("Identify Motors")
            enabled:    root.motorsEnabled && root.throttlePercent > 0 && !root.controller.running && !root._rebootRequired && !root.motorTestActive
            onClicked:  root.controller.start(root.throttlePercent)
        }

        QGCButton {
            objectName: "motorIdentify_cancelButton"
            text:       qsTr("Cancel")
            enabled:    root.controller.running
            onClicked:  root.controller.cancel()
        }
    }

    QGCLabel {
        anchors.horizontalCenter:   frameDiagram.horizontalCenter
        text:                       qsTr("Front")
    }

    Item {
        id:     frameDiagram
        width:  root._diagramSize
        height: width

        readonly property real _orbitRadius: (width - root._positionSize) / 2

        Rectangle {
            anchors.centerIn:   parent
            width:              root._positionSize
            height:             width
            radius:             width / 4
            color:              qgcPal.windowPanel
            border.color:       qgcPal.borderSubtle

            QGCColoredImage {
                anchors.centerIn:   parent
                width:              parent.width / 2
                height:             width
                source:             "/qmlimages/ArrowDirection.svg"
                color:              qgcPal.textPrimary
            }
        }

        Repeater {
            model: root.controller.positionAngles

            Rectangle {
                id:         positionCircle
                objectName: "motorIdentify_position" + index

                required property int   index
                required property real  modelData

                // Positions are in motor order, so the motor which belongs at a position has the same index
                readonly property int   _motor:         root.controller.selectedPositions.indexOf(index)
                readonly property bool  _assigned:      _motor !== -1
                readonly property bool  _wrong:         _assigned && _motor !== index
                readonly property bool  _selectable:    root.controller.motorPulsing && !_assigned
                readonly property real  _radians:       modelData * Math.PI / 180

                x:              (frameDiagram.width / 2) + (frameDiagram._orbitRadius * Math.sin(_radians)) - (width / 2)
                y:              (frameDiagram.height / 2) - (frameDiagram._orbitRadius * Math.cos(_radians)) - (height / 2)
                width:          root._positionSize
                height:         width
                radius:         width / 2
                color:          _selectable && positionMouseArea.containsMouse ? qgcPal.accentSubtle : qgcPal.windowCard
                border.width:   ScreenTools.defaultFontPixelWidth / 2
                border.color:   _wrong ? qgcPal.colorRed : (_assigned ? qgcPal.colorGreen : (_selectable ? qgcPal.accent : qgcPal.borderSubtle))

                Column {
                    anchors.centerIn: parent

                    QGCLabel {
                        objectName:                 "motorIdentify_positionLabel" + positionCircle.index
                        anchors.horizontalCenter:   parent.horizontalCenter
                        text:                       positionCircle._assigned ? root._motorName(positionCircle._motor) : "?"
                        font.pointSize:             ScreenTools.largeFontPointSize
                    }

                    QGCLabel {
                        objectName:                 "motorIdentify_expectedLabel" + positionCircle.index
                        anchors.horizontalCenter:   parent.horizontalCenter
                        text:                       qsTr("Expected %1").arg(root._motorName(positionCircle.index))
                        font.pointSize:             ScreenTools.smallFontPointSize
                        visible:                    positionCircle._wrong
                    }
                }

                MouseArea {
                    id:             positionMouseArea
                    objectName:     "motorIdentify_positionArea" + positionCircle.index
                    anchors.fill:   parent
                    hoverEnabled:   true
                    enabled:        positionCircle._selectable
                    onClicked:      root.controller.selectPosition(positionCircle.index)
                }
            }
        }
    }

    Repeater {
        model: root.controller.remapChanges

        QGCLabel {
            required property string modelData

            text: modelData
        }
    }

    QGCButton {
        objectName: "motorIdentify_applyButton"
        text:       qsTr("Apply Motor Order Fix")
        visible:    root.controller.remapChanges.length > 0
        enabled:    !root._armed && !root.motorTestActive
        onClicked:  root.controller.remapMotors()
    }
}
