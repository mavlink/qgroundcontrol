#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class VehicleFactGroupTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _attitudeSource();
    void _escGroupDiscovery();
    void _attitudeQuaternionReprOffsetRates_data();
    void _attitudeQuaternionReprOffsetRates();
    void _altitudeTuningSetpoint_data();
    void _altitudeTuningSetpoint();
};
