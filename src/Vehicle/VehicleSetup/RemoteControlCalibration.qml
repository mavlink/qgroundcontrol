import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Arranges the calibration controls and channel monitor of the Radio page
ColumnLayout {
    id: root
    spacing: ScreenTools.defaultFontPixelHeight

    required property var controller
    property Component additionalSetupComponent

    // Controllers need access to these UI elements
    property alias statusText: commands.statusText
    property alias cancelButton: commands.cancelButton
    property alias nextButton: commands.nextButton

    property real _channelValueDisplayWidth: ScreenTools.defaultFontPixelWidth * 30

    QGCPalette { id: qgcPal; colorGroupEnabled: root.enabled }

    RowLayout {
        // Keep the controls together when the content below is wider
        Layout.fillWidth: false

        RemoteControlAttitudeControls {
            Layout.alignment: Qt.AlignTop
            controller: root.controller
        }

        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: stickDisplay.width + _margins * 2
            implicitHeight: stickDisplay.height + _margins * 2
            border.color: qgcPal.textPrimary
            border.width: 1
            color: qgcPal.window
            radius: ScreenTools.defaultBorderRadius

            property real _margins: ScreenTools.defaultFontPixelHeight / 2

            RemoteControlStickDisplay {
                id: stickDisplay
                x: parent._margins
                y: parent._margins
                controller: root.controller
            }
        }
    }

    RemoteControlCalibrationCommands {
        id: commands
        controller: root.controller
    }

    Rectangle {
        id: separator
        Layout.fillWidth: true
        implicitHeight: 1
        color: qgcPal.textPrimary
    }

    // Additional Setup + Channel Monitor
    RowLayout {
        Layout.fillWidth: true
        spacing: ScreenTools.defaultFontPixelHeight

        Loader {
            id: additionalSetupLoader
            Layout.alignment: Qt.AlignTop
            sourceComponent: additionalSetupComponent
        }

        ColumnLayout {
            Layout.alignment: Qt.AlignTop
            Layout.fillWidth: true
            Layout.preferredWidth: root._channelValueDisplayWidth
            spacing: ScreenTools.defaultFontPixelHeight

            RemoteControlChannelMonitor {
                id: channelMonitor
                Layout.fillWidth: true
                twoColumn: false
                channelCount: controller.channelCount
                channelValueMin: controller.channelValueMin
                channelValueMax: controller.channelValueMax

                Connections {
                    target: controller
                    onRawChannelValueChanged: (channel, channelValue) => channelMonitor.rawChannelValueChanged(channel, channelValue)
                }
            }
        }
    }
}
