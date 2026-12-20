import QtQuick

import QGroundControl
import QGroundControl.Controls

Item {
    anchors.fill: parent

    FactPanelController { id: controller; }

    property Fact _failsafeBatteryEnable:     controller.getParameterFact(-1, "BATT_FS_LOW_ACT", false)
    property Fact _failsafeEKFEnable:         controller.getParameterFact(-1, "FS_EKF_ACTION")
    property Fact _failsafeGCSEnable:         controller.getParameterFact(-1, "FS_GCS_ENABLE")
    property Fact _failsafeLeakEnable:        controller.getParameterFact(-1, "FS_LEAK_ENABLE")
    property Fact _failsafePilotEnable:       controller.getParameterFact(-1, "FS_PILOT_INPUT")
    property Fact _failsafeTemperatureEnable: controller.getParameterFact(-1, "FS_TEMP_ENABLE")
    property Fact _failsafePressureEnable:    controller.getParameterFact(-1, "FS_PRESS_ENABLE")

    Column {
        anchors.fill: parent

        VehicleSummaryRow {
            labelText: qsTr("GCS failsafe:")
            valueText: _failsafeGCSEnable.enumOrValueString
        }
        VehicleSummaryRow {
            labelText: qsTr("Leak failsafe:")
            valueText: _failsafeLeakEnable.enumOrValueString
        }
        VehicleSummaryRow {
            labelText: qsTr("Battery failsafe:")
            valueText: {
                if (!_failsafeBatteryEnable) {
                    return qsTr("Disabled")
                }
                return _failsafeBatteryEnable.enumOrValueString
            }
        }
        VehicleSummaryRow {
            labelText: qsTr("EKF failsafe:")
            valueText: _failsafeEKFEnable.enumOrValueString
        }
        VehicleSummaryRow {
            labelText: qsTr("Pilot Input failsafe:")
            valueText: _failsafePilotEnable.enumOrValueString
        }
        VehicleSummaryRow {
            labelText: qsTr("Int. Temperature failsafe:")
            valueText: _failsafeTemperatureEnable.enumOrValueString
        }
        VehicleSummaryRow {
            labelText: qsTr("Int. Pressure failsafe:")
            valueText: _failsafePressureEnable.enumOrValueString
        }
    }
}
