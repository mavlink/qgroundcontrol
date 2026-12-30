#include "JoystickConfigControllerTest.h"

#include <functional>
#include <memory>

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "JoystickConfigController.h"
#include "JoystickSDL.h"
#include "MockJoystick.h"
#include "StubJoystick.h"

namespace {

/// The calibration wizard on a mock joystick in joystick mode, fed raw channel values directly
struct CalibrationWizard
{
    explicit CalibrationWizard(const QString& name, const QList<int>& halfRangeTriggerChannels = {})
        : joystick(MockJoystick::create(name, 6, 8, 1))
    {
        if (!joystick) {
            return;
        }
        // The controller reads them when it is given the joystick
        joystick->setHalfRangeTriggerChannels(halfRangeTriggerChannels);
        controller.setProperty("statusText", QVariant::fromValue(&statusText));
        controller.setProperty("cancelButton", QVariant::fromValue(&cancelButton));
        controller.setProperty("nextButton", QVariant::fromValue(&nextButton));
        controller.setProperty("joystickMode", true);
        controller.setProperty("joystick", QVariant::fromValue(static_cast<Joystick*>(joystick.get())));
    }

    void feed(int channel, int value)
    {
        values[channel] = value;
        controller._rawChannelValuesChanged(values);
    }

    /// Feeds the value until @p done holds: stick detection needs it held while it settles
    bool feedUntil(int channel, int value, const std::function<bool()>& done)
    {
        return UnitTest::waitForCondition(
            [&]() {
                feed(channel, value);
                return done();
            },
            TestTimeout::mediumMs(), u"wizard step transition");
    }

    bool feedUntilStatus(int channel, int value, const QString& status)
    {
        return feedUntil(channel, value, [&]() { return statusText.property("text").toString().contains(status); });
    }

    // Declared before the controller so it outlives it
    const std::unique_ptr<MockJoystick> joystick;
    QQuickItem statusText;
    QQuickItem cancelButton;
    QQuickItem nextButton;
    JoystickConfigController controller;
    QVector<int> values = QVector<int>(6, 0);
};

}  // namespace

void JoystickConfigControllerTest::initTestCase()
{
    VehicleTest::initTestCase();
    QVERIFY(JoystickSDL::init());
}

void JoystickConfigControllerTest::init()
{
    VehicleTest::init();

    // Vehicle bring-up noise from MockLink component metadata, unrelated to this suite
    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg, QRegularExpression(QStringLiteral("Metadata json schema validation failed")));
    // The controller destructor stops configuration polling, which these tests never start:
    // values are fed directly through _rawChannelValuesChanged for determinism
    ignoreLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression(QStringLiteral("Joystick not polling for configuration")));
    // Vehicle readiness is re-evaluated against the MockLink vehicle while the wizard is open or completes
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression(QStringLiteral("Configuration tasks remain")));
}

// A full-range stick bound to a half-range gamepad trigger output is clamped at the center
// point, so the throttle-down step can never complete. The controller must emit
// halfRangeStickSuspected so the UI can offer switching to raw joystick mode (#11017).
void JoystickConfigControllerTest::_halfRangeStickSuspectedTest()
{
    // The misdetected radio's throttle lands on an SDL trigger output; only trigger-bound
    // channels are watched for the half-range clamp
    CalibrationWizard wizard(QStringLiteral("HalfRange Controller"), {4, 5});
    QVERIFY(wizard.joystick && wizard.joystick->isValid());
    JoystickConfigController& controller = wizard.controller;
    QCOMPARE(controller.joystick(), wizard.joystick.get());

    constexpr int throttleChannel = 4;

    // Establish the channel count, then start the wizard at the sticks-neutral step
    wizard.feed(throttleChannel, 0);
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());

    // Sticks centered, Next saves trims and advances to the throttle-up step
    wizard.feed(throttleChannel, 0);
    controller.nextButtonClicked();

    // Full upward deflection, held until stick detection settles and the wizard advances
    // to the throttle-down step
    QVERIFY(wizard.feedUntilStatus(throttleChannel, 32767, QStringLiteral("all the way down")));

    QSignalSpy suspectedSpy(&controller, &RemoteControlCalibrationController::halfRangeStickSuspected);

    // Fast clamped pull-down: the trigger output floor is 0, exactly the joystick-mode center
    // point. No high sample is fed in this step, so detection must rely on the channel maximum
    // recorded during the throttle-up step
    for (const int value : {24000, 16000, 8000, 0}) {
        wizard.feed(throttleChannel, value);
    }
    QVERIFY(wizard.feedUntil(throttleChannel, 0, [&]() { return suspectedSpy.count() > 0; }));

    QCOMPARE(suspectedSpy.count(), 1);
    const QList<QVariant> arguments = suspectedSpy.takeFirst();
    QCOMPARE(arguments.at(1).toInt(), throttleChannel);

    // A stick with genuine full downward travel completes the step normally, and the
    // signal is latched so it is not emitted again during this calibration
    QVERIFY(wizard.feedUntilStatus(throttleChannel, -32768, QStringLiteral("Yaw")));
    QCOMPARE(suspectedSpy.count(), 0);

    controller.cancelButtonClicked();
    QVERIFY(!controller.calibrating());
}

// A centering stick bound to a trigger output rests mid-range (~16384), so pushing it fully up
// moves less than the stick-detection threshold and the throttle-up step stalls with no
// recovery. The controller must emit halfRangeStickSuspected from the detection step so the UI
// can offer switching to raw joystick mode (#11017).
void JoystickConfigControllerTest::_halfRangeStickSuspectedAtDetectTest()
{
    CalibrationWizard wizard(QStringLiteral("MidRest Controller"), {4, 5});
    QVERIFY(wizard.joystick && wizard.joystick->isValid());
    JoystickConfigController& controller = wizard.controller;
    QCOMPARE(controller.joystick(), wizard.joystick.get());

    constexpr int throttleChannel = 4;
    constexpr int auxSwitchChannel = 5;
    constexpr int midRestValue = 16384;
    // The aux channel models a switch bound to the other trigger output, resting at the
    // ceiling: with no movement from rest it must never arm the suspect dwell
    wizard.values[auxSwitchChannel] = 32767;

    // Establish the channel count, then start the wizard with the stick at its mid-range rest
    wizard.feed(throttleChannel, midRestValue);
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());

    // Sticks "centered" (throttle resting mid-range), Next advances to the throttle-up step
    wizard.feed(throttleChannel, midRestValue);
    controller.nextButtonClicked();

    QSignalSpy suspectedSpy(&controller, &RemoteControlCalibrationController::halfRangeStickSuspected);

    // Full upward deflection pins the channel at the trigger ceiling, but the travel from rest
    // (16383) stays below the detection threshold so the step can never advance
    QVERIFY(wizard.feedUntil(throttleChannel, 32767, [&]() { return suspectedSpy.count() > 0; }));

    QCOMPARE(suspectedSpy.count(), 1);
    const QList<QVariant> arguments = suspectedSpy.takeFirst();
    QCOMPARE(arguments.at(1).toInt(), throttleChannel);

    controller.cancelButtonClicked();
    QVERIFY(!controller.calibrating());
}

// A non-centering throttle rests at its minimum, but manual control conversion expects a -1..1
// range around the center: a bottom-rest center would command 50% throttle at stick fully down.
// A completed calibration must store the travel midpoint as the throttle center (#11017 review).
void JoystickConfigControllerTest::_nonCenteredThrottleMidpointCenterTest()
{
    CalibrationWizard wizard(QStringLiteral("Midpoint Controller"));
    QVERIFY(wizard.joystick && wizard.joystick->isValid());
    JoystickConfigController& controller = wizard.controller;
    controller.setCenteredThrottle(false);

    constexpr int rollChannel = 0;
    constexpr int pitchChannel = 1;
    constexpr int throttleChannel = 2;
    constexpr int yawChannel = 3;
    // Asymmetric throttle travel so the midpoint is distinguishable from both rest and zero
    constexpr int throttleMax = 30000;

    wizard.feed(throttleChannel, 0);
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());
    controller.nextButtonClicked();  // trims saved, throttle-up step

    QVERIFY(wizard.feedUntilStatus(throttleChannel, throttleMax, QStringLiteral("all the way down")));
    QVERIFY(wizard.feedUntilStatus(throttleChannel, -32768, QStringLiteral("Yaw")));
    QVERIFY(wizard.feedUntilStatus(yawChannel, 32767, QStringLiteral("left")));
    QVERIFY(wizard.feedUntilStatus(yawChannel, -32768, QStringLiteral("Roll")));
    QVERIFY(wizard.feedUntilStatus(rollChannel, 32767, QStringLiteral("left")));
    QVERIFY(wizard.feedUntilStatus(rollChannel, -32768, QStringLiteral("Pitch")));
    QVERIFY(wizard.feedUntilStatus(pitchChannel, 32767, QStringLiteral("down")));
    QVERIFY(wizard.feedUntilStatus(pitchChannel, -32768, QStringLiteral("captured")));

    controller.nextButtonClicked();  // save calibration
    QVERIFY(wizard.joystick->settings()->calibrated()->rawValue().toBool());

    const Joystick::AxisCalibration_t throttleCalibration = wizard.joystick->getAxisCalibration(throttleChannel);
    QCOMPARE(throttleCalibration.min, -32768);
    QCOMPARE(throttleCalibration.max, throttleMax);
    QCOMPARE(throttleCalibration.center, -32768 + ((throttleMax - -32768) / 2));
}

// Android reports no axis values until the first movement. Leaving the neutral step before that
// would save placeholder rest values, so a trigger's jump to its real rest position would be
// detected as the throttle stick and the throttle-down step could never complete.
void JoystickConfigControllerTest::_calibrateBeforeFirstAxisValuesTest()
{
    CalibrationWizard wizard(QStringLiteral("Unreported Controller"));
    QVERIFY(wizard.joystick && wizard.joystick->isValid());
    JoystickConfigController& controller = wizard.controller;

    constexpr int throttleChannel = 2;
    constexpr int triggerChannel = 5;
    const QString moveStickText = QStringLiteral("Move any stick");

    QCOMPARE(controller.channelCount(), wizard.joystick->axisCount());
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());
    QVERIFY(!wizard.nextButton.isEnabled());
    QVERIFY(wizard.statusText.property("text").toString().contains(moveStickText));

    wizard.feed(triggerChannel, -32768);
    QVERIFY(wizard.nextButton.isEnabled());
    QVERIFY(!wizard.statusText.property("text").toString().contains(moveStickText));
    controller.nextButtonClicked();

    QVERIFY(wizard.feedUntilStatus(throttleChannel, 32767, QStringLiteral("all the way down")));
    QVERIFY(wizard.feedUntilStatus(throttleChannel, -32768, QStringLiteral("Yaw")));

    controller.cancelButtonClicked();
    QVERIFY(!controller.calibrating());
}

// Reading the calibration of the extra axes would write past the channel array, over the function mapping
void JoystickConfigControllerTest::_moreAxesThanChannelsTest()
{
    StubJoystick joystick(QStringLiteral("Many Axes Controller"), QGCMAVLinkTypes::maxRcChannels + 8);
    JoystickConfigController controller;
    controller.setProperty("joystick", QVariant::fromValue(static_cast<Joystick*>(&joystick)));

    QCOMPARE(controller.channelCount(), static_cast<int>(QGCMAVLinkTypes::maxRcChannels));
    QVERIFY(!controller.rollChannelMapped());
    QVERIFY(!controller.pitchChannelMapped());
    QVERIFY(!controller.yawChannelMapped());
    QVERIFY(!controller.throttleChannelMapped());
}

UT_REGISTER_TEST(JoystickConfigControllerTest)
