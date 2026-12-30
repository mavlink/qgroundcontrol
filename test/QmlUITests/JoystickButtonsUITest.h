#pragma once

#include <memory>

#include "MockJoystick.h"
#include "VehicleConfigUITestBase.h"

/// UI tests for the Buttons tab of the Joystick setup page, with a virtual joystick and a PX4 MockLink vehicle connected
class JoystickButtonsUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void cleanup() override;

    void _actionDialogSetsActions();

private:
    static void _refreshJoysticks();

    std::unique_ptr<MockJoystick> _mockJoystick;
};
