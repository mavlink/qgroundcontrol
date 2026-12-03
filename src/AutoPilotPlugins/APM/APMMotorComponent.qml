import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.AutoPilotPlugins.Common

MotorComponent {
    id: apmMotorPage

    property APMMotorIdentificationController _identifyController: APMMotorIdentificationController { }

    userLetterMotorIndices:     true
    motorTestButtonsEnabled:    !_identifyController.running
    extraContent:               _identifyController.supported ? identificationComponent : null

    // A finished run is spinning nothing, and stopping the motors shouldn't throw its result away
    onMotorsStopped: {
        if (_identifyController.running) {
            _identifyController.cancel()
        }
    }

    Component {
        id: identificationComponent

        APMMotorIdentification {
            controller:         apmMotorPage._identifyController
            motorsEnabled:      apmMotorPage.motorsEnabled
            motorTestActive:    apmMotorPage.motorTestActive
            throttlePercent:    apmMotorPage.throttlePercent
        }
    }
}
