#pragma once

#include "StateMachineTest.h"

/// Tests for the vehicle states, with an offline vehicle or without one
class VehicleStatesTest : public StateMachineTest
{
    Q_OBJECT

private slots:
    void _testStatesConstructWithoutVehicle();
    UT_PARAMETERIZED_TEST(_testVehicleStatesFailWithoutVehicle);
    UT_PARAMETERIZED_TEST(_testWaitForMavlinkMessageCompletesOnFirstMatch);
    UT_PARAMETERIZED_TEST(_testWaitForParamResponseEndsOnItsAnswer);
    void _testWaitForParamResponseForgetsEarlierError();
};
