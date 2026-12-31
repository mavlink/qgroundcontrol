#pragma once

#include "BaseClasses/VehicleTest.h"

/// Verifies APMFirmwarePlugin rewrites ArduPilot PARAM_VALUE messages, which carry every value as a cast
/// float, into MAVLink's bytewise mavlink_param_union_t encoding with no indeterminate bytes.
class APMParamValueTest : public VehicleTest
{
    Q_OBJECT

public:
    explicit APMParamValueTest(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_ARDUPILOTMEGA);
        setShareVehicle();
    }

private slots:
    void _supportedTypeReencodedBytewise_data();
    void _supportedTypeReencodedBytewise();
    void _unsupportedTypeReencodedAsZero();
};
