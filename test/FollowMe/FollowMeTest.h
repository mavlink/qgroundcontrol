#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class FollowMeTest : public VehicleTestManualConnect
{
    Q_OBJECT

protected slots:
    void init() override;

private slots:
    void _testFollowMe();
    void _reportsEachFixOnce();
    void _motionPolicyReports_data();
    void _motionPolicyReports();
    void _fallbackAltitudePerVehicle();
    void _enabledWithVehicleConnected();
};
