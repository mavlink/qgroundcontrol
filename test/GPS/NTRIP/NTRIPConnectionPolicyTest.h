#pragma once

#include "NTRIP/Support/NTRIPTestBase.h"

class NTRIPConnectionPolicyTest : public GPSTest::NTRIPTestBase
{
    Q_OBJECT

private slots:
    void _vehicleGateWaitsForAVehicle();
    void _vehicleGateHoldsThroughAShortLoss();
    void _vehicleGateCountsAReceiver();
    void _vehicleGateFollowsTheOption();
    void _vehicleGateWaitsInsteadOfRetrying();
    void _vehicleAndNetworkAvailability_data();
    void _vehicleAndNetworkAvailability();
    void _vehicleLostDuringBackoff();
};
