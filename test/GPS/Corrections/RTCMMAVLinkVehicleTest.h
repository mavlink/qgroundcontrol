#pragma once

#include "BaseClasses/CommsTest.h"

class RTCMMAVLinkVehicleTest : public CommsTest
{
    Q_OBJECT

private slots:
    void _admissionFollowsLinkLifetime();
    void _settingSelectsVehicles();
    void _highLatencyLinkExcluded();
    void _mixedLatencyVehicles();
    void _primaryLinkLatencySwitch();
    void _replayExcludedFromLiveAdmissions();
};
