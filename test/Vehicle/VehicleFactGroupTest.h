#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

/// Each test connects its own MockLink, so it can choose a PX4 or ArduPilot vehicle
class VehicleFactGroupTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _attitudeQuaternionReprOffsetRates_data();
    void _attitudeQuaternionReprOffsetRates();
    void _altitudeTuningSetpoint_data();
    void _altitudeTuningSetpoint();
    void _navControllerOutputLegacySender();
    void _navControllerOutputSetpoints_data();
    void _navControllerOutputSetpoints();
    void _navControllerOutputFlagsThenNone();
};
