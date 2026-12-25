#pragma once

#include <memory>

#include "BaseClasses/VehicleTest.h"
#include "MAVLinkLib.h"

class WheelJoystick;

/// What a racing wheel with pedals sends to a connected vehicle: MANUAL_CONTROL and RC_CHANNELS_OVERRIDE built from
/// calibrated, trimmed and mixed axes, as received by MockLink
class JoystickVehicleTest : public VehicleTest
{
    Q_OBJECT

public:
    JoystickVehicleTest();
    ~JoystickVehicleTest() override;

private slots:
    void init() override;
    void cleanup() override;

    void _wheelAndPedalsMixTest();
    void _assignedAxesTest();
    void _oneSidedThrottleTest();
    void _unassignedThrottleSmoothingTest();
    void _auxAxesManualControlTest();
    void _auxAxesRcOverrideTest();
    void _stickWizardKeepsTrimTest();
    void _pressedButtonsTest();

private:
    /// Calibrates every wheel axis, as the Axes tab does, and returns the wheel to rest
    bool _calibrateWheel();
    /// Sends the current wheel position once and returns the MANUAL_CONTROL the vehicle received
    bool _sendAxes(mavlink_manual_control_t& manualControl);
    /// Returns the last RC_CHANNELS_OVERRIDE the vehicle received, once more than @a previousCount arrived
    bool _receivedRcOverride(int previousCount, mavlink_rc_channels_override_t& rcOverride);

    std::unique_ptr<WheelJoystick> _wheel;
    QVariant _enabledVehicleIds;
};
