#include "JoystickConfigControllerTest.h"

#include <memory>

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "JoystickConfigController.h"
#include "JoystickSDL.h"
#include "MockJoystick.h"

void JoystickConfigControllerTest::initTestCase()
{
    VehicleTest::initTestCase();
    QVERIFY(JoystickSDL::init());
}

// A full-range stick bound to a half-range gamepad trigger output is clamped at the center
// point, so the throttle-down step can never complete. The controller must emit
// halfRangeStickSuspected so the UI can offer switching to raw joystick mode (#11017).
void JoystickConfigControllerTest::_halfRangeStickSuspectedTest()
{
    auto mockJoystick =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("HalfRange Controller"), 6, 8, 1));
    QVERIFY(mockJoystick && mockJoystick->isValid());
    // The misdetected radio's throttle lands on an SDL trigger output; only trigger-bound
    // channels are watched for the half-range clamp
    mockJoystick->setHalfRangeTriggerChannels({4, 5});

    // Vehicle bring-up noise from MockLink component metadata, unrelated to this test
    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed")));
    // The controller destructor stops configuration polling, which this test never starts:
    // values are fed directly through _rawChannelValuesChanged for determinism
    ignoreLogMessage("Joystick.Joystick", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Joystick not polling for configuration")));

    QQuickItem statusText;
    QQuickItem cancelButton;
    QQuickItem nextButton;

    JoystickConfigController controller;
    controller.setProperty("statusText", QVariant::fromValue(&statusText));
    controller.setProperty("cancelButton", QVariant::fromValue(&cancelButton));
    controller.setProperty("nextButton", QVariant::fromValue(&nextButton));
    controller.setProperty("joystickMode", true);
    controller.setProperty("joystick", QVariant::fromValue(static_cast<Joystick*>(mockJoystick.get())));
    QCOMPARE(controller.joystick(), mockJoystick.get());

    constexpr int throttleChannel = 4;
    constexpr int channelCount = 6;
    auto feedValues = [&controller](int throttleValue) {
        QVector<int> values(channelCount, 0);
        values[throttleChannel] = throttleValue;
        controller._rawChannelValuesChanged(values);
    };

    // Establish the channel count, then start the wizard at the sticks-neutral step
    feedValues(0);
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());

    // Sticks centered, Next saves trims and advances to the throttle-up step
    feedValues(0);
    controller.nextButtonClicked();

    // Full upward deflection, held until stick detection settles and the wizard advances
    // to the throttle-down step
    QVERIFY(UnitTest::waitForCondition(
        [&]() {
            feedValues(32767);
            return statusText.property("text").toString().contains(QStringLiteral("all the way down"));
        },
        TestTimeout::mediumMs(), u"throttle-down step reached"));

    QSignalSpy suspectedSpy(&controller, &RemoteControlCalibrationController::halfRangeStickSuspected);
    QVERIFY(suspectedSpy.isValid());

    // Fast clamped pull-down: the trigger output floor is 0, exactly the joystick-mode center
    // point. No high sample is fed in this step, so detection must rely on the channel maximum
    // recorded during the throttle-up step
    for (const int value : {24000, 16000, 8000, 0}) {
        feedValues(value);
    }
    QVERIFY(UnitTest::waitForCondition(
        [&]() {
            feedValues(0);
            return suspectedSpy.count() > 0;
        },
        TestTimeout::mediumMs(), u"half-range stick suspected"));

    QCOMPARE(suspectedSpy.count(), 1);
    const QList<QVariant> arguments = suspectedSpy.takeFirst();
    QCOMPARE(arguments.at(1).toInt(), throttleChannel);

    // A stick with genuine full downward travel completes the step normally, and the
    // signal is latched so it is not emitted again during this calibration
    QVERIFY(UnitTest::waitForCondition(
        [&]() {
            feedValues(-32768);
            return statusText.property("text").toString().contains(QStringLiteral("Yaw"));
        },
        TestTimeout::mediumMs(), u"throttle-down step completed"));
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
    auto mockJoystick =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("MidRest Controller"), 6, 8, 1));
    QVERIFY(mockJoystick && mockJoystick->isValid());
    mockJoystick->setHalfRangeTriggerChannels({4, 5});

    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed")));
    ignoreLogMessage("Joystick.Joystick", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Joystick not polling for configuration")));
    // Vehicle readiness is re-evaluated against the MockLink vehicle while the wizard is open
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Configuration tasks remain")));

    QQuickItem statusText;
    QQuickItem cancelButton;
    QQuickItem nextButton;

    JoystickConfigController controller;
    controller.setProperty("statusText", QVariant::fromValue(&statusText));
    controller.setProperty("cancelButton", QVariant::fromValue(&cancelButton));
    controller.setProperty("nextButton", QVariant::fromValue(&nextButton));
    controller.setProperty("joystickMode", true);
    controller.setProperty("joystick", QVariant::fromValue(static_cast<Joystick*>(mockJoystick.get())));
    QCOMPARE(controller.joystick(), mockJoystick.get());

    constexpr int throttleChannel = 4;
    constexpr int auxSwitchChannel = 5;
    constexpr int channelCount = 6;
    constexpr int midRestValue = 16384;
    // The aux channel models a switch bound to the other trigger output, resting at the
    // ceiling: with no movement from rest it must never arm the suspect dwell
    auto feedValues = [&controller](int throttleValue) {
        QVector<int> values(channelCount, 0);
        values[throttleChannel] = throttleValue;
        values[auxSwitchChannel] = 32767;
        controller._rawChannelValuesChanged(values);
    };

    // Establish the channel count, then start the wizard with the stick at its mid-range rest
    feedValues(midRestValue);
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());

    // Sticks "centered" (throttle resting mid-range), Next advances to the throttle-up step
    feedValues(midRestValue);
    controller.nextButtonClicked();

    QSignalSpy suspectedSpy(&controller, &RemoteControlCalibrationController::halfRangeStickSuspected);
    QVERIFY(suspectedSpy.isValid());

    // Full upward deflection pins the channel at the trigger ceiling, but the travel from rest
    // (16383) stays below the detection threshold so the step can never advance
    QVERIFY(UnitTest::waitForCondition(
        [&]() {
            feedValues(32767);
            return suspectedSpy.count() > 0;
        },
        TestTimeout::mediumMs(), u"half-range stick suspected at detection"));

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
    auto mockJoystick =
        std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Midpoint Controller"), 6, 8, 1));
    QVERIFY(mockJoystick && mockJoystick->isValid());

    ignoreLogMessage("ComponentInformation.CompInfoGeneral", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Metadata json schema validation failed")));
    ignoreLogMessage("Joystick.Joystick", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Joystick not polling for configuration")));
    // Completing the calibration re-evaluates vehicle readiness against the MockLink vehicle
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Configuration tasks remain")));

    QQuickItem statusText;
    QQuickItem cancelButton;
    QQuickItem nextButton;

    JoystickConfigController controller;
    controller.setProperty("statusText", QVariant::fromValue(&statusText));
    controller.setProperty("cancelButton", QVariant::fromValue(&cancelButton));
    controller.setProperty("nextButton", QVariant::fromValue(&nextButton));
    controller.setProperty("joystickMode", true);
    controller.setProperty("joystick", QVariant::fromValue(static_cast<Joystick*>(mockJoystick.get())));
    controller.setCenteredThrottle(false);

    constexpr int rollChannel = 0;
    constexpr int pitchChannel = 1;
    constexpr int throttleChannel = 2;
    constexpr int yawChannel = 3;
    // Asymmetric throttle travel so the midpoint is distinguishable from both rest and zero
    constexpr int throttleMax = 30000;

    QVector<int> values(6, 0);
    auto feed = [&controller, &values](int channel, int value) {
        values[channel] = value;
        controller._rawChannelValuesChanged(values);
    };
    auto driveTo = [&](int channel, int value, const QString& nextStatus) {
        return UnitTest::waitForCondition(
            [&]() {
                feed(channel, value);
                return statusText.property("text").toString().contains(nextStatus);
            },
            TestTimeout::mediumMs(), u"wizard step transition");
    };

    feed(throttleChannel, 0);
    controller.nextButtonClicked();
    QVERIFY(controller.calibrating());
    controller.nextButtonClicked();  // trims saved, throttle-up step

    QVERIFY(driveTo(throttleChannel, throttleMax, QStringLiteral("all the way down")));
    QVERIFY(driveTo(throttleChannel, -32768, QStringLiteral("Yaw")));
    QVERIFY(driveTo(yawChannel, 32767, QStringLiteral("left")));
    QVERIFY(driveTo(yawChannel, -32768, QStringLiteral("Roll")));
    QVERIFY(driveTo(rollChannel, 32767, QStringLiteral("left")));
    QVERIFY(driveTo(rollChannel, -32768, QStringLiteral("Pitch")));
    QVERIFY(driveTo(pitchChannel, 32767, QStringLiteral("down")));
    QVERIFY(driveTo(pitchChannel, -32768, QStringLiteral("captured")));

    controller.nextButtonClicked();  // save calibration
    QVERIFY(mockJoystick->settings()->calibrated()->rawValue().toBool());

    const Joystick::AxisCalibration_t throttleCalibration = mockJoystick->getAxisCalibration(throttleChannel);
    QCOMPARE(throttleCalibration.min, -32768);
    QCOMPARE(throttleCalibration.max, throttleMax);
    QCOMPARE(throttleCalibration.center, -32768 + ((throttleMax - -32768) / 2));
}

UT_REGISTER_TEST(JoystickConfigControllerTest, TestLabel::Integration, TestLabel::Joystick)
