import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Buttons which run the calibration, and the instructions for the current step
RowLayout {
    id: root
    Layout.fillWidth: true
    // Wrap the status text to the page instead of widening the page to fit it
    Layout.preferredWidth: 0
    spacing: ScreenTools.defaultFontPixelWidth

    required property var controller

    // Controllers need access to these UI elements
    property alias statusText: statusText
    property alias cancelButton: cancelButton
    property alias nextButton: nextButton

    QGCButton {
        id: cancelButton
        text: qsTr("Cancel")
        onClicked: controller.cancelButtonClicked()
    }

    QGCButton {
        text: qsTr("One-Sided")
        visible: controller.oneSidedButtonVisible
        onClicked: controller.oneSidedButtonClicked()
    }

    QGCButton {
        id: nextButton
        primary: true
        text: qsTr("Calibrate")

        onClicked: {
            if (text === qsTr("Calibrate")) {
                if (controller.channelCount < controller.minChannelCount) {
                    let errorMessage = ""
                    let title = ""
                    if (controller.joystickMode) {
                        title = qsTr("Joystick Not Ready")
                        errorMessage = qsTr("%1 axes or more are needed to fly. Joystick is reporting %2 axes.").arg(controller.minChannelCount).arg(controller.channelCount)
                    } else {
                        title = qsTr("Not Ready")
                        errorMessage = controller.channelCount === 0 ? qsTr("Please turn on RC transmitter.") : qsTr("%1 channels or more are needed to fly.").arg(controller.minChannelCount)
                    }
                    QGroundControl.showMessageDialog(root, title, errorMessage)
                    return
                } else if (!controller.joystickMode) {
                    QGroundControl.showMessageDialog(root, qsTr("Zero Trims"),
                                                    qsTr("Before calibrating you should zero all your trims and subtrims. Click Ok to start Calibration.\n\n%1").arg(
                                                        (QGroundControl.multiVehicleManager.activeVehicle.px4Firmware ? "" : qsTr("Please ensure all motor power is disconnected AND all props are removed from the vehicle."))),
                                                    Dialog.Ok,
                                                    function() { controller.nextButtonClicked() })
                    return
                }
            }
            controller.nextButtonClicked()
        }
    }

    QGCLabel {
        id: statusText
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
    }
}
