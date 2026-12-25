#include "JoystickVehicleTest.h"

#include <QtCore/QSettings>
#include <QtTest/QSignalSpy>

#include "Joystick.h"
#include "JoystickConfigController.h"
#include "JoystickManager.h"
#include "JoystickManagerSettings.h"
#include "JoystickSettings.h"
#include "MockLink.h"
#include "Vehicle.h"
#include "WheelJoystick.h"

namespace {

constexpr int kHalfRight = 16384;

}  // namespace

JoystickVehicleTest::JoystickVehicleTest() = default;

JoystickVehicleTest::~JoystickVehicleTest() = default;

void JoystickVehicleTest::init()
{
    VehicleTest::init();

    _wheel = std::make_unique<WheelJoystick>(QStringLiteral("JoystickVehicleTest Wheel"));
    JoystickSettings* const settings = _wheel->settings();
    settings->useDeadband()->setRawValue(false);
    settings->throttleModeCenterZero()->setRawValue(false);
    settings->additionalAxesFunction()->setRawValue(0);
    settings->axisFrequencyHz()->setRawValue(200);
    QVERIFY(_calibrateWheel());

    // The wheel is the active joystick and is enabled for the vehicle
    JoystickManager* const manager = JoystickManager::instance();
    Fact* const enabledVehicleIds = manager->_joystickManagerSettings->joystickEnabledVehiclesIds();
    _enabledVehicleIds = enabledVehicleIds->rawValue();
    enabledVehicleIds->setRawValue(QString::number(vehicle()->id()));
    manager->_activeJoystick = _wheel.get();
    QVERIFY(manager->activeJoystickEnabledForActiveVehicle());

    _wheel->_pollingVehicle = vehicle();
    _wheel->_pollingFlags = Joystick::PollingForVehicle;
    _wheel->_axisElapsedTimer.start();
}

void JoystickVehicleTest::cleanup()
{
    if (_wheel) {
        _wheel->_pollingFlags = Joystick::PollingNone;
        _wheel->_pollingVehicle = nullptr;

        JoystickManager* const manager = JoystickManager::instance();
        manager->_activeJoystick = nullptr;
        manager->_joystickManagerSettings->joystickEnabledVehiclesIds()->setRawValue(_enabledVehicleIds);

        // Each test starts from a freshly calibrated wheel without assignments or mixes
        QSettings settings;
        settings.remove(_wheel->_joystickSettings.settingsGroup());
        _wheel.reset();
    }

    VehicleTest::cleanup();
}

bool JoystickVehicleTest::_calibrateWheel()
{
    // On the Axes tab: full lock both ways with every pedal and the handbrake fully used, then everything released
    _wheel->startAxisCalibration();
    _wheel->setPosition(Joystick::AxisMin, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored, Joystick::AxisMax);
    _wheel->_recordAxisCalibrationValues(_wheel->axisValues());
    _wheel->setPosition(Joystick::AxisMax, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored, Joystick::AxisMax);
    _wheel->_recordAxisCalibrationValues(_wheel->axisValues());
    _wheel->setPosition(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
    _wheel->_recordAxisCalibrationValues(_wheel->axisValues());
    _wheel->finishAxisCalibration();
    return _wheel->settings()->calibrated()->rawValue().toBool();
}

bool JoystickVehicleTest::_sendAxes(mavlink_manual_control_t& manualControl)
{
    const int axisDelay = static_cast<int>(1000.0 / _wheel->settings()->axisFrequencyHz()->rawValue().toDouble());
    if (!QTest::qWaitFor([this, axisDelay]() { return _wheel->_axisElapsedTimer.elapsed() >= axisDelay; }, TestTimeout::mediumMs())) {
        return false;
    }

    QSignalSpy axisValuesSpy(_wheel.get(), &Joystick::axisValues);
    const int previousCount = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_MANUAL_CONTROL);
    _wheel->_handleAxis();
    if (axisValuesSpy.count() != 1) {
        return false;
    }

    mavlink_message_t message;
    if (!QTest::qWaitFor(
            [this, previousCount, &message]() {
                return (mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_MANUAL_CONTROL) > previousCount) &&
                    mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_MANUAL_CONTROL, message);
            },
            TestTimeout::mediumMs())) {
        return false;
    }
    mavlink_msg_manual_control_decode(&message, &manualControl);
    return true;
}

bool JoystickVehicleTest::_receivedRcOverride(int previousCount, mavlink_rc_channels_override_t& rcOverride)
{
    mavlink_message_t message;
    if (!QTest::qWaitFor(
            [this, previousCount, &message]() {
                return (mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_RC_CHANNELS_OVERRIDE) > previousCount) &&
                    mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_RC_CHANNELS_OVERRIDE, message);
            },
            TestTimeout::mediumMs())) {
        return false;
    }
    mavlink_msg_rc_channels_override_decode(&message, &rcOverride);
    return true;
}

void JoystickVehicleTest::_wheelAndPedalsMixTest()
{
    // An RC car: the wheel steers on roll and throttle is the gas pedal minus the brake pedal
    _wheel->setAxisMixInputs(Joystick::rollFunction, {WheelJoystick::mixInput(WheelJoystick::kSteeringAxis, 1.0)});
    _wheel->setAxisMixInputs(Joystick::throttleFunction, {WheelJoystick::mixInput(WheelJoystick::kGasAxis, 1.0), WheelJoystick::mixInput(WheelJoystick::kBrakeAxis, -1.0)});
    mavlink_manual_control_t manualControl{};

    // Wheel centered and pedals released: straight ahead, throttle in the middle of its 0 to 1000 range
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.target, static_cast<uint8_t>(vehicle()->id()));
    QCOMPARE(manualControl.y, static_cast<int16_t>(0));
    QCOMPARE(manualControl.z, static_cast<int16_t>(500));
    QCOMPARE(manualControl.x, static_cast<int16_t>(0));
    QCOMPARE(manualControl.r, static_cast<int16_t>(0));
    QCOMPARE(manualControl.enabled_extensions, static_cast<uint8_t>(0));

    // Half right with the gas floored
    _wheel->setPosition(kHalfRight, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.y, static_cast<int16_t>(500));
    QCOMPARE(manualControl.z, static_cast<int16_t>(1000));

    // Full left with the brake floored
    _wheel->setPosition(Joystick::AxisMin, WheelJoystick::kPedalReleased, WheelJoystick::kPedalFloored);
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.y, static_cast<int16_t>(-1000));
    QCOMPARE(manualControl.z, static_cast<int16_t>(0));

    // Both pedals floored cancel out
    _wheel->setPosition(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored);
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.z, static_cast<int16_t>(500));

    // The car pulls left, so the steering is trimmed 2% right
    _wheel->setAxisTrim(WheelJoystick::kSteeringAxis, 0.02);
    _wheel->setPosition(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.y, static_cast<int16_t>(20));
}

void JoystickVehicleTest::_assignedAxesTest()
{
    // The wheel assigned directly to yaw through the stick mapping, without any mix
    _wheel->_setJoystickAxisForAxisFunction(Joystick::yawFunction, WheelJoystick::kSteeringAxis);
    _wheel->setPosition(kHalfRight, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
    mavlink_manual_control_t manualControl{};
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.r, static_cast<int16_t>(500));

    // Outputs with neither an assigned axis nor a mix stay centered, and throttle stays at zero
    QCOMPARE(manualControl.y, static_cast<int16_t>(0));
    QCOMPARE(manualControl.x, static_cast<int16_t>(0));
    QCOMPARE(manualControl.z, static_cast<int16_t>(0));
}

void JoystickVehicleTest::_oneSidedThrottleTest()
{
    // The gas pedal assigned directly to a non-centered throttle: released is idle, not half throttle
    _wheel->_setJoystickAxisForAxisFunction(Joystick::throttleFunction, WheelJoystick::kGasAxis);
    mavlink_manual_control_t manualControl{};
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.z, static_cast<int16_t>(0));

    _wheel->setPosition(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.z, static_cast<int16_t>(1000));
}

void JoystickVehicleTest::_unassignedThrottleSmoothingTest()
{
    // Smoothing integrates the throttle input: once the gas pedal has run it up, unassigning the
    // throttle must not keep that thrust nor start winding it down from there
    _wheel->settings()->throttleSmoothing()->setRawValue(true);
    _wheel->_setJoystickAxisForAxisFunction(Joystick::throttleFunction, WheelJoystick::kGasAxis);
    _wheel->setPosition(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
    mavlink_manual_control_t manualControl{};
    for (int i = 0; i < 60; i++) {
        QVERIFY(_sendAxes(manualControl));
    }
    QCOMPARE(manualControl.z, static_cast<int16_t>(1000));

    _wheel->_axisFunctionToJoystickAxisMap.remove(Joystick::throttleFunction);
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.z, static_cast<int16_t>(0));
}

void JoystickVehicleTest::_auxAxesManualControlTest()
{
    JoystickSettings* const settings = _wheel->settings();
    settings->enableManualControlPitchExtension()->setRawValue(true);
    settings->enableManualControlRollExtension()->setRawValue(true);
    settings->enableAdditionalAxis1()->setRawValue(true);
    settings->enableAdditionalAxis2()->setRawValue(true);
    settings->enableAdditionalAxis3()->setRawValue(true);
    settings->enableAdditionalAxis4()->setRawValue(true);
    settings->enableAdditionalAxis5()->setRawValue(true);
    settings->enableAdditionalAxis6()->setRawValue(true);

    // Turning outputs on asks for a new calibration before the joystick sends again
    QVERIFY(!settings->calibrated()->rawValue().toBool());
    QVERIFY(_calibrateWheel());

    _wheel->setAxisMixInputs(Joystick::pitchExtensionFunction, {WheelJoystick::mixInput(WheelJoystick::kClutchAxis, 1.0)});
    _wheel->setAxisMixInputs(Joystick::rollExtensionFunction, {WheelJoystick::mixInput(WheelJoystick::kSteeringAxis, 1.0)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis1Function, {WheelJoystick::mixInput(WheelJoystick::kClutchAxis, 0.5)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis2Function, {WheelJoystick::mixInput(WheelJoystick::kHandbrakeAxis, 1.0)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis3Function, {WheelJoystick::mixInput(WheelJoystick::kGasAxis, 1.0, true)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis4Function, {WheelJoystick::mixInput(WheelJoystick::kSteeringAxis, 2.0)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis5Function, {WheelJoystick::mixInput(WheelJoystick::kClutchAxis, 1.0), WheelJoystick::mixInput(WheelJoystick::kGasAxis, -1.0)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis6Function, {WheelJoystick::mixInput(WheelJoystick::kBrakeAxis, 1.0)});

    // Half right, gas and clutch floored, brake released, handbrake pulled halfway
    _wheel->setPosition(kHalfRight, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased, WheelJoystick::kPedalFloored, 0);
    mavlink_manual_control_t manualControl{};
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.enabled_extensions, static_cast<uint8_t>(0xFF));
    QCOMPARE(manualControl.s, static_cast<int16_t>(1000));
    QCOMPARE(manualControl.t, static_cast<int16_t>(500));
    QCOMPARE(manualControl.aux1, static_cast<int16_t>(500));
    QCOMPARE(manualControl.aux2, static_cast<int16_t>(500));
    QCOMPARE(manualControl.aux3, static_cast<int16_t>(-1000));
    QCOMPARE(manualControl.aux4, static_cast<int16_t>(1000));
    QCOMPARE(manualControl.aux5, static_cast<int16_t>(0));
    QCOMPARE(manualControl.aux6, static_cast<int16_t>(0));

    // Enabled outputs without input are not sent
    _wheel->setAxisMixInputs(Joystick::additionalAxis6Function, {});
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.enabled_extensions, static_cast<uint8_t>(0x7F));
}

void JoystickVehicleTest::_auxAxesRcOverrideTest()
{
    JoystickSettings* const settings = _wheel->settings();
    settings->additionalAxesFunction()->setRawValue(1);
    settings->enableAdditionalAxis1()->setRawValue(true);
    settings->enableAdditionalAxis2()->setRawValue(true);
    settings->enableAdditionalAxis3()->setRawValue(true);
    settings->enableAdditionalAxis4()->setRawValue(true);
    settings->enableAdditionalAxis5()->setRawValue(true);
    settings->enableAdditionalAxis6()->setRawValue(true);
    QVERIFY(_calibrateWheel());

    // RC channels 5 to 10: the clutch, the handbrake lever assigned directly, and mixes of the other axes
    _wheel->setAxisMixInputs(Joystick::additionalAxis1Function, {WheelJoystick::mixInput(WheelJoystick::kClutchAxis, 1.0)});
    _wheel->_setJoystickAxisForAxisFunction(Joystick::additionalAxis2Function, WheelJoystick::kHandbrakeAxis);
    _wheel->setAxisMixInputs(Joystick::additionalAxis3Function, {WheelJoystick::mixInput(WheelJoystick::kGasAxis, 1.0, true)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis4Function, {WheelJoystick::mixInput(WheelJoystick::kSteeringAxis, 1.0)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis5Function, {WheelJoystick::mixInput(WheelJoystick::kBrakeAxis, 1.0)});
    _wheel->setAxisMixInputs(Joystick::additionalAxis6Function, {WheelJoystick::mixInput(WheelJoystick::kClutchAxis, 0.5)});

    _wheel->setPosition(kHalfRight, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased, WheelJoystick::kPedalFloored, 0);
    int previousCount = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_RC_CHANNELS_OVERRIDE);
    mavlink_manual_control_t manualControl{};
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.enabled_extensions, static_cast<uint8_t>(0));

    mavlink_rc_channels_override_t rcOverride{};
    QVERIFY(_receivedRcOverride(previousCount, rcOverride));
    QCOMPARE(rcOverride.chan1_raw, static_cast<uint16_t>(UINT16_MAX));
    QCOMPARE(rcOverride.chan5_raw, static_cast<uint16_t>(2000));
    QCOMPARE(rcOverride.chan6_raw, static_cast<uint16_t>(1500));
    QCOMPARE(rcOverride.chan7_raw, static_cast<uint16_t>(1000));
    QCOMPARE(rcOverride.chan8_raw, static_cast<uint16_t>(1750));
    QCOMPARE(rcOverride.chan9_raw, static_cast<uint16_t>(1500));
    QCOMPARE(rcOverride.chan10_raw, static_cast<uint16_t>(1750));

    // Turning the aux outputs off hands the channels back to the RC transmitter
    settings->enableAdditionalAxis1()->setRawValue(false);
    settings->enableAdditionalAxis2()->setRawValue(false);
    settings->enableAdditionalAxis3()->setRawValue(false);
    settings->enableAdditionalAxis4()->setRawValue(false);
    settings->enableAdditionalAxis5()->setRawValue(false);
    settings->enableAdditionalAxis6()->setRawValue(false);
    QVERIFY(_calibrateWheel());
    previousCount = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_RC_CHANNELS_OVERRIDE);
    QVERIFY(_sendAxes(manualControl));
    QVERIFY(_receivedRcOverride(previousCount, rcOverride));
    QCOMPARE(rcOverride.chan5_raw, static_cast<uint16_t>(0));
    QCOMPARE(rcOverride.chan8_raw, static_cast<uint16_t>(0));
    QCOMPARE(rcOverride.chan9_raw, static_cast<uint16_t>(UINT16_MAX - 1));
    QCOMPARE(rcOverride.chan10_raw, static_cast<uint16_t>(UINT16_MAX - 1));
}

void JoystickVehicleTest::_stickWizardKeepsTrimTest()
{
    // The steering was trimmed 3% right on the Axes tab before the stick wizard calibrated the wheel again
    _wheel->setAxisTrim(WheelJoystick::kSteeringAxis, 0.03);
    {
        JoystickConfigController controller;
        controller._setJoystick(_wheel.get());
        controller._saveStoredCalibrationValues();
    }

    QVERIFY(qAbs(_wheel->getAxisCalibration(WheelJoystick::kSteeringAxis).trim - 0.03f) < 0.0001f);
    _wheel->_loadFromSettingsIntoCalibrationData();
    QVERIFY(qAbs(_wheel->getAxisCalibration(WheelJoystick::kSteeringAxis).trim - 0.03f) < 0.0001f);
}

UT_REGISTER_TEST(JoystickVehicleTest)

void JoystickVehicleTest::_pressedButtonsTest()
{
    // The vehicle receives buttons 0 to 31. Higher ones, up to the wheel's last, must not show up as other buttons.
    for (const int buttonIndex : {1, 17, 32, 64, WheelJoystick::kButtonCount - 1}) {
        _wheel->_buttonEventStates[buttonIndex] = Joystick::ButtonEventDownTransition;
    }
    mavlink_manual_control_t manualControl{};
    QVERIFY(_sendAxes(manualControl));
    QCOMPARE(manualControl.buttons, static_cast<uint16_t>(1U << 1));
    QCOMPARE(manualControl.buttons2, static_cast<uint16_t>(1U << 1));
}
