import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

/// Live value of each attitude function and enabled extension, with the deadband of each axis for joysticks
ColumnLayout {
    id: root
    spacing: ScreenTools.defaultFontPixelHeight

    required property var controller
    property var joystickSettings: null ///< Settings of the joystick being configured, null for RC
    property color barColor: qgcPal.windowCard

    property real _channelValueDisplayWidth: ScreenTools.defaultFontPixelWidth * 30
    property bool _deadbandAvailable: !!joystickSettings &&
                                      [..._attitudeAxes, ..._extensionAxes, ..._additionalAxes].some(axis => joystickSettings[axis.deadband].userVisible)
    property real _deadbandFieldWidth: ScreenTools.defaultFontPixelWidth * 7
    property real _deadbandColumnWidth: _deadbandAvailable ? deadbandHeader.implicitWidth + ScreenTools.defaultFontPixelWidth : 0

    // Property names instead of values: a model which changes with the stick values would recreate the
    // rows on each stick movement, losing the text being typed into the deadband fields
    readonly property var _attitudeAxes: [
        { name: qsTr("Pitch"), mapped: "pitchChannelMapped", value: "adjustedPitchChannelValue", deadband: "pitchDeadbandPct" },
        { name: qsTr("Roll"), mapped: "rollChannelMapped", value: "adjustedRollChannelValue", deadband: "rollDeadbandPct" },
        { name: qsTr("Yaw"), mapped: "yawChannelMapped", value: "adjustedYawChannelValue", deadband: "yawDeadbandPct" },
        { name: qsTr("Throttle"), mapped: "throttleChannelMapped", value: "adjustedThrottleChannelValue", deadband: "throttleDeadbandPct" }
    ]
    readonly property var _extensionAxes: [
        { name: qsTr("Pitch"), enabled: "pitchExtensionEnabled", mapped: "pitchExtensionChannelMapped", value: "adjustedPitchExtensionChannelValue", deadband: "pitchExtensionDeadbandPct" },
        { name: qsTr("Roll"), enabled: "rollExtensionEnabled", mapped: "rollExtensionChannelMapped", value: "adjustedRollExtensionChannelValue", deadband: "rollExtensionDeadbandPct" }
    ]
    readonly property var _additionalAxes: [
        { name: qsTr("Aux 1"), enabled: "additionalAxis1Enabled", mapped: "additionalAxis1ChannelMapped", value: "adjustedAdditionalAxis1ChannelValue", deadband: "additionalAxis1DeadbandPct" },
        { name: qsTr("Aux 2"), enabled: "additionalAxis2Enabled", mapped: "additionalAxis2ChannelMapped", value: "adjustedAdditionalAxis2ChannelValue", deadband: "additionalAxis2DeadbandPct" },
        { name: qsTr("Aux 3"), enabled: "additionalAxis3Enabled", mapped: "additionalAxis3ChannelMapped", value: "adjustedAdditionalAxis3ChannelValue", deadband: "additionalAxis3DeadbandPct" },
        { name: qsTr("Aux 4"), enabled: "additionalAxis4Enabled", mapped: "additionalAxis4ChannelMapped", value: "adjustedAdditionalAxis4ChannelValue", deadband: "additionalAxis4DeadbandPct" },
        { name: qsTr("Aux 5"), enabled: "additionalAxis5Enabled", mapped: "additionalAxis5ChannelMapped", value: "adjustedAdditionalAxis5ChannelValue", deadband: "additionalAxis5DeadbandPct" },
        { name: qsTr("Aux 6"), enabled: "additionalAxis6Enabled", mapped: "additionalAxis6ChannelMapped", value: "adjustedAdditionalAxis6ChannelValue", deadband: "additionalAxis6DeadbandPct" }
    ]

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    RowLayout {
        Layout.fillWidth: true
        spacing: ScreenTools.defaultFontPixelWidth

        QGCLabel {
            Layout.fillWidth: true
            text: qsTr("Attitude Controls")
        }

        QGCLabel {
            id: deadbandHeader
            text: qsTr("Deadband")
            visible: root._deadbandAvailable
        }
    }

    Repeater {
        model: root._attitudeAxes
        delegate: axisRowComponent
    }

    QGCLabel {
        text: qsTr("Aux Extensions")
        visible: root._extensionAxes.some(axis => controller[axis.enabled])
    }

    Repeater {
        model: root._extensionAxes
        delegate: axisRowComponent
    }

    QGCLabel {
        text: qsTr("Additional Axes")
        visible: root._additionalAxes.some(axis => controller[axis.enabled])
    }

    Repeater {
        model: root._additionalAxes
        delegate: axisRowComponent
    }

    Component {
        id: axisRowComponent

        RowLayout {
            id: axisRow
            Layout.fillWidth: true
            Layout.rightMargin: _deadbandVisible ? 0 : root._deadbandColumnWidth
            spacing: ScreenTools.defaultFontPixelWidth
            visible: modelData.enabled === undefined || controller[modelData.enabled]

            required property var modelData

            readonly property Fact _deadbandFact: root.joystickSettings ? root.joystickSettings[modelData.deadband] : null
            readonly property bool _deadbandVisible: !!_deadbandFact && _deadbandFact.userVisible

            QGCLabel {
                Layout.fillWidth: true
                Layout.minimumWidth: implicitWidth
                text: axisRow.modelData.name
            }

            RemoteControlChannelValueDisplay {
                Layout.preferredWidth: root._channelValueDisplayWidth
                mode: RemoteControlChannelValueDisplay.MappedValue
                channelValueMin: controller.channelValueMin
                channelValueMax: controller.channelValueMax
                barColor: root.barColor
                channelMapped: controller[axisRow.modelData.mapped]
                channelValue: controller[axisRow.modelData.value]
                deadbandPct: axisRow._deadbandFact ? axisRow._deadbandFact.rawValue : 0
            }

            FactTextField {
                objectName: "joystick_" + axisRow.modelData.deadband
                Layout.preferredWidth: root._deadbandFieldWidth
                Layout.rightMargin: Math.max(0, deadbandHeader.implicitWidth - root._deadbandFieldWidth)
                fact: axisRow._deadbandFact
                visible: axisRow._deadbandVisible
                enabled: !controller.calibrating
            }
        }
    }
}
