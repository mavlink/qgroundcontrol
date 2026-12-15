#pragma once

#include "BaseClasses/CommsTest.h"

class NTRIPConnectedVehiclesTest : public CommsTest
{
    Q_OBJECT

private slots:
    void _streamFollowsLiveVehicles();
    void _lastLiveVehicleControlsStreaming();
};
