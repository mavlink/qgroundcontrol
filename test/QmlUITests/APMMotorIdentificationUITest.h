#pragma once

#include "VehicleConfigUITestBase.h"

/// UI test of the ArduPilot Motors page motor identification section against a MockLink: clicks the real
/// controls to identify the motors, fix a wrong motor order, and cancel a run.
class APMMotorIdentificationUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

public:
    APMMotorIdentificationUITest() = default;

protected slots:
    void init() override;

private slots:
    void _testFixWrongMotorOrder();
    void _testStopAndSafetySwitchCancel();
    void _testDisabledDuringManualMotorTest();
    void _testNotOfferedForRover();

private:
    void _openMotorsPage();
    /// Turns the safety switch on and sets the throttle slider
    void _enableMotors(int throttlePercent);
    bool _clickOnPage(const QString& objectName);
    /// Waits for the motor to pulse, which is when the diagram takes a click, then clicks the position
    void _selectPosition(int position);
};
