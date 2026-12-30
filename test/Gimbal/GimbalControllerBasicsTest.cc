#include "GimbalControllerBasicsTest.h"

#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fact.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "GimbalControllerSettings.h"
#include "MAVLinkProtocol.h"
#include "MavlinkSettings.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MultiSignalSpy.h"
#include "MultiVehicleManager.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "StubJoystick.h"
#include "UnitTest.h"
#include "Vehicle.h"

namespace {

constexpr float kVehicleHeadingDeg = 90.0f;
constexpr float kGimbalBodyYawDeg = 20.0f;
constexpr uint8_t kOtherSysId = 42;
constexpr uint8_t kOtherCompId = 190;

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
    QVERIFY(!QTest::qWaitFor([mock, pitchYawBefore]() { return mock->lastPitchYawCommand().count > pitchYawBefore; }, kNoCommandWindowMs));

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
        kNoCommandWindowMs));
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
    QVERIFY(!QTest::qWaitFor([mock, &cmd]() { return mock->lastSetAttitudeCommand().count > cmd.count; }, kNoCommandWindowMs));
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
    QVERIFY(!QTest::qWaitFor([mock, afterStop]() { return mock->lastSetAttitudeCommand().count > afterStop; }, kNoCommandWindowMs));
}

void GimbalControllerBasicsTest::_testControlLostWhileTurning()
{
    GimbalController* const controller = gimbalController();
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());
    controller->gimbalYawStart(1);
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().yawRateDegS > 0.0f, TestTimeout::mediumMs());

    QSignalSpy popupSpy(controller, &GimbalController::showAcquireGimbalControlPopup);
    mock->setPrimaryControl(kOtherSysId, kOtherCompId);
    mock->sendGimbalManagerStatusNow();
    QVERIFY_SIGNAL_COUNT_WAIT(popupSpy, 1, TestTimeout::mediumMs());

    // The user is asked once: not again for each resend, nor for the release of the button
    controller->gimbalYawStop();
    QVERIFY_SIGNAL_COUNT_STAYS(popupSpy, 1, kNoCommandWindowMs);
}

void GimbalControllerBasicsTest::_testJoystickLostWhileTurning_data()
{
    QTest::addColumn<bool>("configuring");

    QTest::newRow("detached from the vehicle") << false;
    QTest::newRow("taken over by the configuration") << true;
}

void GimbalControllerBasicsTest::_testJoystickLostWhileTurning()
{
    QFETCH(bool, configuring);

    GimbalController* const controller = gimbalController();
    MockLinkGimbal* const mock = mockGimbal();

    controller->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(activeGimbal()->gimbalHaveControl(), TestTimeout::longMs());

    StubJoystick joystick(QStringLiteral("GimbalStubJoystick"));
    if (!configuring) {
        // Polls for the configuration alone, as polling for a vehicle needs the active joystick
        joystick.startConfiguration();
    }
    joystick._pollingVehicle = _vehicle;
    controller->gimbalYawStart(1);
    QVERIFY_TRUE_WAIT(mock->lastSetAttitudeCommand().yawRateDegS > 0.0f, TestTimeout::mediumMs());

    if (configuring) {
        joystick.startConfiguration();
    } else {
        joystick._stopAllPollingForVehicle();
    }

    QVERIFY_TRUE_WAIT(_near(mock->lastSetAttitudeCommand().yawRateDegS, 0.0f), TestTimeout::mediumMs());
    const int afterStop = mock->lastSetAttitudeCommand().count;
    QVERIFY(!QTest::qWaitFor([mock, afterStop]() { return mock->lastSetAttitudeCommand().count > afterStop; }, kNoCommandWindowMs));
}

void GimbalControllerBasicsTest::_testRateCommand()
{
    GimbalController* const controller = gimbalController();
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
    QVERIFY(!QTest::qWaitFor([mock, afterStop]() { return mock->lastSetAttitudeCommand().count > afterStop; }, kNoCommandWindowMs));
}

UT_REGISTER_TEST(GimbalControllerBasicsTest)
