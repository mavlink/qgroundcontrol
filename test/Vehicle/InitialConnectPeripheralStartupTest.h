#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class InitialConnectPeripheralStartupTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _noCameraOrGimbalRequestsBeforeInitialConnectComplete();
    void _forwardsAdsbTraffic();
};
