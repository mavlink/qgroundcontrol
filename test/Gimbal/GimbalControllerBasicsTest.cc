#include "GimbalControllerBasicsTest.h"

#include <functional>
#include <memory>

#include <QtCore/QEvent>
#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fact.h"
#include "Fixtures/VehicleTime.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "GimbalControllerSettings.h"
#include "JoystickManager.h"
#include "JoystickManagerSettings.h"
#include "MAVLinkProtocol.h"
#include "MavlinkSettings.h"
#include "MockConfiguration.h"
#include "MockJoystick.h"
#include "MockLink.h"
#include "MultiSignalSpy.h"
#include "MultiVehicleManager.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "UnitTest.h"
#include "Vehicle.h"

namespace {

constexpr float kVehicleHeadingDeg = 90.0f;
constexpr float kGimbalBodyYawDeg = 20.0f;
constexpr uint8_t kOtherSysId = 42;
constexpr uint8_t kOtherCompId = 190;

enum class ControlChange
{
    Takeover,
    BriefTakeover,
    Unowned,
    Release
};

enum class JoystickChange
{
    Restart,
    Configure,
    SwitchVehicle
};

}  // namespace

void GimbalControllerBasicsTest::_testDiscovery()
{
    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();

    QCOMPARE(controller->gimbals()->count(), 1);
    QCOMPARE(controller->gimbals()->get(0), gimbal);
    QCOMPARE(gimbal->deviceId()->rawValue().toUInt(), static_cast<uint>(MAV_COMP_ID_GIMBAL));
    QCOMPARE(gimbal->managerCompid()->rawValue().toUInt(), static_cast<uint>(MAV_COMP_ID_AUTOPILOT1));

    // Telemetry fact group is registered as gimbal<managerCompid><deviceId>
    const QString factGroupName = QStringLiteral("gimbal%1%2").arg(MAV_COMP_ID_AUTOPILOT1).arg(MAV_COMP_ID_GIMBAL);
    QCOMPARE(_vehicle->getFactGroup(factGroupName), gimbal);

    QVERIFY(gimbal->supportsYawLock());
    QVERIFY(gimbal->supportsRetract());
}

void GimbalControllerBasicsTest::_testCapabilityFlags()
{
    QVERIFY_NO_FAILURE(_disconnectMockLink());

    MockConfiguration* const config = new MockConfiguration(QStringLiteral("Gimbal caps MockLink"));
    config->setFirmwareType(MAV_AUTOPILOT_PX4);
    config->setVehicleType(MAV_TYPE_QUADROTOR);
    config->setEnableGimbal(true);
    config->setGimbalHasYawLock(false);
    config->setGimbalHasRetract(false);
    QVERIFY_NO_FAILURE(_connectMockLink([config] { return MockLink::startMockLink(config); }, WaitFor::Vehicle));
    QVERIFY_TRUE_WAIT(activeGimbal() != nullptr, TestTimeout::longMs());

    QVERIFY(!activeGimbal()->supportsYawLock());
    QVERIFY(!activeGimbal()->supportsRetract());
}

void GimbalControllerBasicsTest::_testControlArbitration()
{
    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    QVERIFY(!gimbal->gimbalHaveControl());
    QVERIFY(!gimbal->gimbalOthersHaveControl());

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE) > 0, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());
    QVERIFY(!gimbal->gimbalOthersHaveControl());

    controller->releaseGimbalControl();
    QVERIFY_TRUE_WAIT(!gimbal->gimbalHaveControl(), TestTimeout::longMs());

    // Someone else takes control: commands must be refused and the confirmation popup requested
    mock->setPrimaryControl(kOtherSysId, kOtherCompId);
    mock->sendGimbalManagerStatusNow();
    QVERIFY_TRUE_WAIT(gimbal->gimbalOthersHaveControl(), TestTimeout::mediumMs());

    MultiSignalSpy spy;
    QVERIFY(spy.init(controller));
    const int pitchYawBefore = mock->lastPitchYawCommand().count;

    controller->pointAtPicture(1.0f, 0.0f);

    QVERIFY(spy.emittedOnce("showAcquireGimbalControlPopup"));
    // No command may reach the gimbal
    QVERIFY(!QTest::qWaitFor([mock, pitchYawBefore]() { return mock->lastPitchYawCommand().count > pitchYawBefore; }, noCommandWindowMs()));

    // Control released by the other GCS: a command with nobody in control acquires control implicitly
    mock->setPrimaryControl(0, 0);
    mock->sendGimbalManagerStatusNow();
    QVERIFY_TRUE_WAIT(!gimbal->gimbalOthersHaveControl(), TestTimeout::mediumMs());
    QVERIFY(!gimbal->gimbalHaveControl());
    const int configureBefore = _mockLink->receivedMavCommandCount(MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE);

    controller->sendPitchBodyYaw(0.0f, 0.0f, false);

    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE) > configureBefore, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > pitchYawBefore, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());
}

void GimbalControllerBasicsTest::_testWideGcsSystemIdBlocksControl()
{
    GimbalController* const controller = gimbalController();
    MockLinkGimbal* const mock = mockGimbal();
    Fact* const gcsSystemId = SettingsManager::instance()->mavlinkSettings()->gcsMavlinkSystemID();
    gcsSystemId->setRawValue(0x800001ffU);

    const int configureBefore = _mockLink->receivedMavCommandCount(MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE);
    const int pitchYawBefore = mock->lastPitchYawCommand().count;
    const QRegularExpression unavailable(QStringLiteral("Gimbal control unavailable.*ID 2147484159"));

    // GIMBAL_MANAGER_STATUS can't name a wide GCS id, so control is refused rather than claimed with a garbled id.
    expectAppMessage(unavailable);
    controller->acquireGimbalControl();
    verifyExpectedLogMessage();

    expectAppMessage(unavailable);
    controller->sendPitchBodyYaw(0.0f, 0.0f, false);
    verifyExpectedLogMessage();

    // No command may reach the gimbal
    QVERIFY(!QTest::qWaitFor(
        [this, mock, configureBefore, pitchYawBefore]() {
            return (_mockLink->receivedMavCommandCount(MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE) > configureBefore) || (mock->lastPitchYawCommand().count > pitchYawBefore);
        },
        noCommandWindowMs()));
}

void GimbalControllerBasicsTest::_testYawLockRoundTrip()
{
    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    PUSH_ATTITUDE(kVehicleHeadingDeg, kGimbalBodyYawDeg, MockLinkGimbal::DeltaYawMode::Unknown, 0.0f);
    QVERIFY(!gimbal->yawLock());

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    controller->setGimbalYawLock(true);
    QVERIFY_TRUE_WAIT(mock->yawLock(), TestTimeout::mediumMs());
    QVERIFY(mock->lastPitchYawCommand().flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK);
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(gimbal->yawLock(), TestTimeout::mediumMs());

    controller->setGimbalYawLock(false);
    QVERIFY_TRUE_WAIT(!mock->yawLock(), TestTimeout::mediumMs());
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(!gimbal->yawLock(), TestTimeout::mediumMs());
}

void GimbalControllerBasicsTest::_testPointAtPicture_data()
{
    QTest::addColumn<float>("pitch");
    QTest::addColumn<float>("x");
    QTest::addColumn<float>("y");
    QTest::addColumn<float>("expectedPitch");
    QTest::addColumn<float>("expectedYawIncrement");

    // For a picture of 90 by 60 degrees
    QTest::newRow("centre") << -20.0f << 0.0f << 0.0f << -20.0f << 0.0f;
    QTest::newRow("right edge") << 0.0f << 1.0f << 0.0f << 0.0f << 45.0f;
    QTest::newRow("halfway to the left edge") << 0.0f << -0.5f << 0.0f << 0.0f << -26.57f;
    QTest::newRow("bottom edge") << -20.0f << 0.0f << -1.0f << -50.0f << 0.0f;
    QTest::newRow("right edge, looking down") << -45.0f << 1.0f << 0.0f << -30.0f << 54.74f;
}

void GimbalControllerBasicsTest::_testPointAtPicture()
{
    QFETCH(float, pitch);
    QFETCH(float, x);
    QFETCH(float, y);
    QFETCH(float, expectedPitch);
    QFETCH(float, expectedYawIncrement);

    GimbalController* const controller = gimbalController();
    MockLinkGimbal* const mock = mockGimbal();
    GimbalControllerSettings* const settings = SettingsManager::instance()->gimbalControllerSettings();
    settings->cameraHFov()->setRawValue(90);
    settings->cameraVFov()->setRawValue(60);

    PUSH_ATTITUDE(kVehicleHeadingDeg, kGimbalBodyYawDeg, MockLinkGimbal::DeltaYawMode::Unknown, 0.0f);
    controller->sendPitchBodyYaw(pitch, kGimbalBodyYawDeg, false);
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > 0, TestTimeout::mediumMs());
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(_near(activeGimbal()->absolutePitch()->rawValue().toFloat(), pitch), TestTimeout::mediumMs());
    const int count = mock->lastPitchYawCommand().count;

    // No camera of the vehicle has the stream: the angles are those of the settings
    QGCVideoStreamInfo stream(mavlink_video_stream_information_t{});
    controller->pointAtPicture(x, y, &stream);

    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    const MockLinkGimbal::PitchYawCommand cmd = mock->lastPitchYawCommand();
    const float expectedYaw = kGimbalBodyYawDeg + expectedYawIncrement;
    QVERIFY2(_near(cmd.yawDeg, expectedYaw), qPrintable(_describe("yaw", cmd.yawDeg, expectedYaw)));
    QVERIFY2(_near(cmd.pitchDeg, expectedPitch), qPrintable(_describe("pitch", cmd.pitchDeg, expectedPitch)));
    QVERIFY(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_IN_VEHICLE_FRAME);
    QVERIFY(!(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK));
}

void GimbalControllerBasicsTest::_testDragPicture()
{
    GimbalController* const controller = gimbalController();
    MockLinkGimbal* const mock = mockGimbal();
    SettingsManager::instance()->gimbalControllerSettings()->cameraSlideSpeed()->setRawValue(30);

    // A drag across more than half the view is no faster than the maximum
    controller->dragPicture(-2.0f, 0.5f);

    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().count > 0, TestTimeout::mediumMs());
    const MockLinkGimbal::SetAttitudeCommand cmd = mock->lastSetAttitudeCommand();
    QVERIFY2(_near(cmd.yawRateDegS, -30.0f), qPrintable(_describe("yaw rate", cmd.yawRateDegS, -30.0f)));
    QVERIFY2(_near(cmd.pitchRateDegS, 15.0f), qPrintable(_describe("pitch rate", cmd.pitchRateDegS, 15.0f)));
    // ArduPilot reports an internal error for one that isn't a number
    QCOMPARE(cmd.rollRateDegS, 0.0f);

    // Whoever drags repeats it: a drag that is gone must not go on
    QVERIFY(!QTest::qWaitFor([mock, &cmd]() { return mock->lastSetAttitudeCommand().count > cmd.count; }, noCommandWindowMs()));
}

void GimbalControllerBasicsTest::_testCommandPaths()
{
    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    int count = mock->lastPitchYawCommand().count;

    controller->sendPitchBodyYaw(-30.0f, 45.0f, false);
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    MockLinkGimbal::PitchYawCommand cmd = mock->lastPitchYawCommand();
    QCOMPARE(cmd.pitchDeg, -30.0f);
    QCOMPARE(cmd.yawDeg, 45.0f);
    QVERIFY(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_IN_VEHICLE_FRAME);
    QVERIFY(!(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK));
    count = cmd.count;

    // Absolute yaw is normalised into [-180, 180] before sending, in both directions
    controller->sendPitchAbsoluteYaw(10.0f, 270.0f, false);
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    cmd = mock->lastPitchYawCommand();
    QCOMPARE(cmd.pitchDeg, 10.0f);
    QCOMPARE(cmd.yawDeg, -90.0f);
    QVERIFY(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK);
    QVERIFY(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_IN_EARTH_FRAME);
    count = cmd.count;

    controller->sendPitchAbsoluteYaw(10.0f, -270.0f, false);
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    cmd = mock->lastPitchYawCommand();
    QCOMPARE(cmd.yawDeg, 90.0f);
    count = cmd.count;

    controller->centerGimbal();
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    cmd = mock->lastPitchYawCommand();
    QCOMPARE(cmd.pitchDeg, 0.0f);
    QCOMPARE(cmd.yawDeg, 0.0f);
    count = cmd.count;

    controller->setGimbalRetract(true);
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    cmd = mock->lastPitchYawCommand();
    QVERIFY(cmd.flags & GIMBAL_MANAGER_FLAGS_RETRACT);
    QCOMPARE(cmd.deviceId, static_cast<uint8_t>(MAV_COMP_ID_GIMBAL));
    count = cmd.count;

    controller->setGimbalRetract(false);
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    cmd = mock->lastPitchYawCommand();
    QVERIFY(!(cmd.flags & GIMBAL_MANAGER_FLAGS_RETRACT));
}

void GimbalControllerBasicsTest::_testAngleCommandKeepsMeasuredPitch()
{
    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();
    const float speed = SettingsManager::instance()->gimbalControllerSettings()->joystickButtonsSpeed()->rawValue().toFloat();
    const auto measuredPitch = [gimbal]() { return gimbal->absolutePitch()->rawValue().toFloat(); };

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    mock->setAttitudeDeg(0.0f, -30.0f, 0.0f);
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(_near(measuredPitch(), -30.0f), TestTimeout::mediumMs());

    // absolutePitch only changes when the gimbal reports its attitude; an angle target clears a held pitch rate
    controller->gimbalPitchStart(-1);
    QCOMPARE(gimbal->pitchRate(), -speed);
    controller->sendPitchBodyYaw(-60.0f, 0.0f, false);
    QVERIFY2(_near(measuredPitch(), -30.0f), qPrintable(_describe("absolutePitch", measuredPitch(), -30.0f)));
    QCOMPARE(gimbal->pitchRate(), 0.0f);
    QCOMPARE(gimbal->yawRate(), 0.0f);

    controller->gimbalPitchStart(1);
    QCOMPARE(gimbal->pitchRate(), speed);
    controller->sendPitchAbsoluteYaw(-60.0f, 90.0f, false);
    QVERIFY2(_near(measuredPitch(), -30.0f), qPrintable(_describe("absolutePitch", measuredPitch(), -30.0f)));
    QCOMPARE(gimbal->pitchRate(), 0.0f);
    QCOMPARE(gimbal->yawRate(), 0.0f);
}

void GimbalControllerBasicsTest::_testCenterAndTilt90YawLock_data()
{
    QTest::addColumn<bool>("preserveYawLock");
    QTest::addColumn<bool>("yawLocked");
    QTest::addColumn<bool>("expectYawLockKept");

    QTest::newRow("preserve on, yaw locked") << true << true << true;
    QTest::newRow("preserve on, yaw follow") << true << false << false;
    QTest::newRow("preserve off, yaw locked") << false << true << false;
    QTest::newRow("preserve off, yaw follow") << false << false << false;
}

void GimbalControllerBasicsTest::_testCenterAndTilt90YawLock()
{
    QFETCH(bool, preserveYawLock);
    QFETCH(bool, yawLocked);
    QFETCH(bool, expectYawLockKept);

    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();
    Fact* const preserveFact = SettingsManager::instance()->gimbalControllerSettings()->preserveYawLockOnPositionCommands();
    preserveFact->setRawValue(preserveYawLock);

    PUSH_ATTITUDE(kVehicleHeadingDeg, kGimbalBodyYawDeg, MockLinkGimbal::DeltaYawMode::Unknown, 0.0f);
    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    if (yawLocked) {
        controller->setGimbalYawLock(true);
        QVERIFY_TRUE_WAIT(mock->yawLock(), TestTimeout::mediumMs());
        mock->sendGimbalDeviceAttitudeStatusNow();
        QVERIFY_TRUE_WAIT(gimbal->yawLock(), TestTimeout::mediumMs());
    }

    const auto verifyFrame = [expectYawLockKept](const MockLinkGimbal::PitchYawCommand& cmd) {
        if (expectYawLockKept) {
            return (cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK) && (cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_IN_EARTH_FRAME);
        }
        return (cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_IN_VEHICLE_FRAME) && !(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK);
    };

    int count = mock->lastPitchYawCommand().count;
    const float expectedCenterYaw = expectYawLockKept ? kVehicleHeadingDeg : 0.0f;
    controller->centerGimbal();
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    MockLinkGimbal::PitchYawCommand cmd = mock->lastPitchYawCommand();
    QCOMPARE(cmd.pitchDeg, 0.0f);
    QVERIFY2(_near(cmd.yawDeg, expectedCenterYaw), qPrintable(_describe("center yaw", cmd.yawDeg, expectedCenterYaw)));
    QVERIFY(verifyFrame(cmd));
    count = cmd.count;

    // Tilt 90 keeps the gimbal's current earth-frame yaw when the lock is preserved
    const float expectedTiltYaw = expectYawLockKept ? gimbal->absoluteYaw()->rawValue().toFloat() : 0.0f;
    controller->tilt90Gimbal();
    QVERIFY_TRUE_WAIT(mock->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    cmd = mock->lastPitchYawCommand();
    QCOMPARE(cmd.pitchDeg, -90.0f);
    QVERIFY2(_near(cmd.yawDeg, expectedTiltYaw), qPrintable(_describe("tilt 90 yaw", cmd.yawDeg, expectedTiltYaw)));
    QVERIFY(verifyFrame(cmd));
}

void GimbalControllerBasicsTest::_testJoystickRateSlots()
{
    GimbalController* const controller = gimbalController();
    auto& clock = useManualClock(ClockTarget::Gimbal);
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();
    const float speed = SettingsManager::instance()->gimbalControllerSettings()->joystickButtonsSpeed()->rawValue().toFloat();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    int count = mock->lastSetAttitudeCommand().count;
    controller->gimbalYawStart(1);
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().count > count, TestTimeout::mediumMs());
    MockLinkGimbal::SetAttitudeCommand cmd = mock->lastSetAttitudeCommand();
    QVERIFY2(_near(cmd.yawRateDegS, speed), qPrintable(_describe("yawRate", cmd.yawRateDegS, speed)));
    QVERIFY2(_near(cmd.pitchRateDegS, 0.0f), qPrintable(_describe("pitchRate", cmd.pitchRateDegS, 0.0f)));
    QCOMPARE(gimbal->yawRate(), speed);

    // While one axis is moving the resend timer keeps the autopilot fed
    count = cmd.count;
    QVERIFY(clock.advanceBy(GimbalController::kRateResend));
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().count > count, TestTimeout::mediumMs());

    controller->gimbalPitchStart(-1);
    QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().pitchRateDegS, -speed), TestTimeout::mediumMs());
    QVERIFY(_near(mock->lastSetAttitudeCommand().yawRateDegS, speed));

    controller->gimbalYawStop();
    QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().yawRateDegS, 0.0f), TestTimeout::mediumMs());
    QVERIFY(_near(mock->lastSetAttitudeCommand().pitchRateDegS, -speed));

    controller->gimbalPitchStop();
    QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().pitchRateDegS, 0.0f), TestTimeout::mediumMs());
    QCOMPARE(gimbal->pitchRate(), 0.0f);
    QCOMPARE(gimbal->yawRate(), 0.0f);

    // Both axes stopped: no further resends
    const int afterStop = mock->lastSetAttitudeCommand().count;
    QVERIFY(clock.advanceBy(5 * GimbalController::kRateResend));
    TestFixtures::deliverPendingMessages(*_mockLink);
    QCOMPARE(mock->lastSetAttitudeCommand().count, afterStop);
}

void GimbalControllerBasicsTest::_testControlLostWhileTurning_data()
{
    QTest::addColumn<ControlChange>("change");

    QTest::newRow("another station takes control") << ControlChange::Takeover;
    QTest::newRow("another station releases before the next resend") << ControlChange::BriefTakeover;
    QTest::newRow("manager clears the owner") << ControlChange::Unowned;
    QTest::newRow("user releases control") << ControlChange::Release;
}

void GimbalControllerBasicsTest::_testControlLostWhileTurning()
{
    QFETCH(ControlChange, change);

    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());
    controller->gimbalYawStart(1);
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().yawRateDegS > 0.0f, TestTimeout::mediumMs());

    QSignalSpy popupSpy(controller, &GimbalController::showAcquireGimbalControlPopup);
    QSignalSpy controlSpy(gimbal, &Gimbal::gimbalHaveControlChanged);
    const bool takeover = (change == ControlChange::Takeover) || (change == ControlChange::BriefTakeover);
    if (change == ControlChange::Release) {
        controller->releaseGimbalControl();
        QCOMPARE(gimbal->yawRate(), 0.0f);
        QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().yawRateDegS, 0.0f), TestTimeout::mediumMs());
    } else {
        if (takeover) {
            mock->setPrimaryControl(kOtherSysId, kOtherCompId);
            mock->sendGimbalManagerStatusNow();
        }
        if (change != ControlChange::Takeover) {
            mock->setPrimaryControl(0, 0);
            mock->sendGimbalManagerStatusNow();
        }
    }
    QVERIFY_SIGNAL_COUNT_WAIT(controlSpy, 1, TestTimeout::mediumMs());
    QCOMPARE(gimbal->yawRate(), 0.0f);

    // Neither the resend timer nor the button release should try to regain control.
    controller->gimbalYawStop();
    QVERIFY_SIGNAL_COUNT_STAYS(controlSpy, 1, noCommandWindowMs());
    QCOMPARE(gimbal->gimbalOthersHaveControl(), change == ControlChange::Takeover);
    QCOMPARE(popupSpy.count(), takeover ? 1 : 0);
}

void GimbalControllerBasicsTest::_testJoystickLostWhileTurning_data()
{
    QTest::addColumn<JoystickChange>("change");

    QTest::newRow("vehicle polling restarts") << JoystickChange::Restart;
    QTest::newRow("configuration takes over") << JoystickChange::Configure;
    QTest::newRow("active vehicle changes") << JoystickChange::SwitchVehicle;
}

void GimbalControllerBasicsTest::_testJoystickLostWhileTurning()
{
    QFETCH(JoystickChange, change);

    GimbalController* const controller = gimbalController();
    MockLinkGimbal* const mock = mockGimbal();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(activeGimbal()->gimbalHaveControl(), TestTimeout::longMs());

    QVERIFY(JoystickSDL::init());
    const QString name = QStringLiteral("Gimbal test joystick");
    std::unique_ptr<MockJoystick> buttons(MockJoystick::create(name, 0, 2, 0));
    QVERIFY(buttons);
    JoystickManager* const manager = JoystickManager::instance();
    const auto cleanup = qScopeGuard([&]() {
        manager->setActiveJoystickEnabledForActiveVehicle(false);
        buttons.reset();
        QMetaObject::invokeMethod(manager, "_checkForAddedOrRemovedJoysticks", Qt::DirectConnection);
    });
    QVERIFY(QMetaObject::invokeMethod(manager, "_checkForAddedOrRemovedJoysticks", Qt::DirectConnection));
    SettingsManager::instance()->joystickManagerSettings()->activeJoystickName()->setRawValue(name);
    Joystick* const joystick = manager->activeJoystick();
    QVERIFY(joystick);
    QCOMPARE(joystick->name(), name);
    joystick->setButtonAction(0, QStringLiteral("Gimbal Right"));
    joystick->setButtonAction(1, QStringLiteral("Gimbal Up"));
    joystick->settings()->calibrated()->setRawValue(true);
    manager->setActiveJoystickEnabledForActiveVehicle(true);
    QVERIFY(buttons->pressButton(0));
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().yawRateDegS > 0.0f, TestTimeout::mediumMs());

    if (change == JoystickChange::SwitchVehicle) {
        const auto [second, link] = connectAdditionalVehicle([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableGimbal); });
        QVERIFY(second && second->gimbalController());
        QVERIFY(link && link->mockLinkGimbal());
        GimbalController* const other = second->gimbalController();
        QTRY_VERIFY_WITH_TIMEOUT(other->activeGimbal(), TestTimeout::longMs());
        other->acquireGimbalControl();
        QTRY_VERIFY_WITH_TIMEOUT(other->activeGimbal()->gimbalHaveControl(), TestTimeout::longMs());

        MultiVehicleManager* const vehicles = MultiVehicleManager::instance();
        vehicles->setActiveVehicle(second);
        QTRY_COMPARE_WITH_TIMEOUT(vehicles->activeVehicle(), second, TestTimeout::mediumMs());
        QTRY_VERIFY_WITH_TIMEOUT(_near(mock->lastSetAttitudeCommand().yawRateDegS, 0.0f), TestTimeout::mediumMs());

        manager->setActiveJoystickEnabledForActiveVehicle(true);
        QVERIFY(buttons->pressButton(1));
        QTRY_VERIFY_WITH_TIMEOUT(link->mockLinkGimbal()->lastSetAttitudeCommand().pitchRateDegS > 0.0f, TestTimeout::mediumMs());
        QCOMPARE(controller->activeGimbal()->pitchRate(), 0.0f);
        QVERIFY(buttons->releaseButton(1));
        QTRY_VERIFY_WITH_TIMEOUT(_near(link->mockLinkGimbal()->lastSetAttitudeCommand().pitchRateDegS, 0.0f), TestTimeout::mediumMs());
        return;
    }

    // Switch polling after the worker has queued the pitch press, just before the GUI receives it.
    struct SwitchPolling : QObject
    {
        std::function<void()> onPress;
        bool eventFilter(QObject* target, QEvent* event) override
        {
            if (event->type() == QEvent::MetaCall) {
                target->removeEventFilter(this);
                onPress();
            }
            return false;
        }
    } handoff;
    handoff.onPress = [change, joystick, manager]() {
        if (change == JoystickChange::Configure) {
            joystick->startConfiguration();
        } else {
            manager->setActiveJoystickEnabledForActiveVehicle(false);
            manager->setActiveJoystickEnabledForActiveVehicle(true);
        }
    };
    joystick->installEventFilter(&handoff);
    QSignalSpy pitchSpy(joystick, &Joystick::gimbalPitchStart);
    QVERIFY(buttons->pressButton(1));

    QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().yawRateDegS, 0.0f), TestTimeout::mediumMs());
    const int afterStop = mock->lastSetAttitudeCommand().count;
    QVERIFY_NO_SIGNAL_WAIT(pitchSpy, noCommandWindowMs());
    QCOMPARE(mock->lastSetAttitudeCommand().count, afterStop);
    if (change == JoystickChange::Configure) {
        joystick->stopConfiguration();
    }

    QSignalSpy releaseSpy(joystick, &Joystick::gimbalPitchStop);
    QVERIFY(buttons->releaseButton(1));
    QVERIFY_SIGNAL_COUNT_WAIT(releaseSpy, 1, TestTimeout::mediumMs());
    QVERIFY(buttons->pressButton(1));
    QTRY_VERIFY_WITH_TIMEOUT(mock->lastSetAttitudeCommand().pitchRateDegS > 0.0f, TestTimeout::mediumMs());
}

void GimbalControllerBasicsTest::_testRateCommand()
{
    GimbalController* const controller = gimbalController();
    auto& clock = useManualClock(ClockTarget::Gimbal);
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    const int countBefore = mock->lastSetAttitudeCommand().count;
    controller->sendGimbalRate(15.0f, -25.0f);
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().count > countBefore, TestTimeout::mediumMs());

    const MockLinkGimbal::SetAttitudeCommand cmd = mock->lastSetAttitudeCommand();
    QVERIFY2(_near(cmd.pitchRateDegS, 15.0f), qPrintable(_describe("pitchRate", cmd.pitchRateDegS, 15.0f)));
    QVERIFY2(_near(cmd.yawRateDegS, -25.0f), qPrintable(_describe("yawRate", cmd.yawRateDegS, -25.0f)));
    QVERIFY(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_IN_VEHICLE_FRAME);
    QVERIFY(!(cmd.flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK));

    // Rate commands preserve the gimbal's current yaw-lock state
    controller->setGimbalYawLock(true);
    QVERIFY_TRUE_WAIT(mock->yawLock(), TestTimeout::mediumMs());
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(gimbal->yawLock(), TestTimeout::mediumMs());
    const int lockedCount = mock->lastSetAttitudeCommand().count;
    controller->sendGimbalRate(5.0f, 5.0f);
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().count > lockedCount, TestTimeout::mediumMs());
    QVERIFY(mock->lastSetAttitudeCommand().flags & GIMBAL_MANAGER_FLAGS_YAW_LOCK);

    // Zero rates stop the resend timer: once the stop message lands, nothing further may arrive
    controller->sendGimbalRate(0.0f, 0.0f);
    QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().pitchRateDegS, 0.0f) && _near(mock->lastSetAttitudeCommand().yawRateDegS, 0.0f), TestTimeout::mediumMs());
    const int afterStop = mock->lastSetAttitudeCommand().count;
    QVERIFY(clock.advanceBy(5 * GimbalController::kRateResend));
    TestFixtures::deliverPendingMessages(*_mockLink);
    QCOMPARE(mock->lastSetAttitudeCommand().count, afterStop);
}

UT_REGISTER_TEST(GimbalControllerBasicsTest)
