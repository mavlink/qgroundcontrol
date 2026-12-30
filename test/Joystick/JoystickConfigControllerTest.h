#pragma once

#include "VehicleTest.h"

/// Tests for JoystickConfigController, the joystick-mode calibration wizard controller
class JoystickConfigControllerTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void init() override;

    void _halfRangeStickSuspectedTest();
    void _halfRangeStickSuspectedAtDetectTest();
    void _nonCenteredThrottleMidpointCenterTest();
    void _calibrateBeforeFirstAxisValuesTest();
    void _moreAxesThanChannelsTest();
};
