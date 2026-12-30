#pragma once

#include <memory>

#include "StubJoystick.h"
#include "VehicleTest.h"

/// Tests for the stick values an enabled joystick sends to the active vehicle
class JoystickVehicleTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void init() override;
    void cleanup() override;

    void _deadbandPerStickTest();
    void _placeholderAxisValuesNotSentTest();

private:
    std::unique_ptr<StubJoystick> _joystick;
};
