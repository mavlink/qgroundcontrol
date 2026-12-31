#include "GimbalControllerDiscoveryTest.h"

#include <optional>

#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fixtures/RAIIFixtures.h"
#include "Fixtures/VehicleTime.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MockLinkCamera.h"
#include "MultiVehicleManager.h"
#include "QGCCameraManager.h"
#include "QmlObjectListModel.h"
#include "UnitTest.h"
#include "Vehicle.h"

namespace {

constexpr uint8_t kAutopilotAttachedDeviceId = 1;
constexpr uint8_t kUnknownGimbalCompId = MAV_COMP_ID_GIMBAL2;
constexpr uint8_t kOutOfRangeDeviceId = 200;
constexpr int kManagerInfoHeartbeatRetries = 6;  // GimbalController::PotentialGimbalManager
constexpr int kStatusIntervalRetries = 6;        // Gimbal::_requestStatusRetries
constexpr int kStatusIntervalFallbackUs = 5000000;
constexpr int kUnansweredAckTimeoutMs = 100;     // the spent retry budget is up to 18 of these
constexpr int kNoNewRequestWindowMs = 300;       // spans several MockLink heartbeats, which trigger requests

}  // namespace

void GimbalControllerDiscoveryTest::_startGimbalMockLink(const std::function<void(MockConfiguration*)>& configure, const std::function<void(MockLinkGimbal*)>& prepareGimbal)
{
    MockConfiguration* const config = new MockConfiguration(QStringLiteral("Gimbal discovery MockLink"));
    config->setFirmwareType(MAV_AUTOPILOT_PX4);
    config->setVehicleType(MAV_TYPE_QUADROTOR);
    config->setEnableGimbal(true);
    if (configure) {
        configure(config);
    }

    QVERIFY_NO_FAILURE(_connectMockLink([config, &prepareGimbal]() -> MockLink* {
        MockLink* const link = MockLink::startMockLink(config);
        MockLinkGimbal* const gimbal = link ? link->mockLinkGimbal() : nullptr;
        if (gimbal && prepareGimbal) {
            prepareGimbal(gimbal);
        }
        return gimbal ? link : nullptr;
    }));
}

GimbalController* GimbalControllerDiscoveryTest::gimbalController() const
{
    return _vehicle ? _vehicle->gimbalController() : nullptr;
}

Gimbal* GimbalControllerDiscoveryTest::activeGimbal() const
{
    GimbalController* const controller = gimbalController();
    return controller ? controller->activeGimbal() : nullptr;
}

MockLinkGimbal* GimbalControllerDiscoveryTest::mockGimbal() const
{
    return _mockLink ? _mockLink->mockLinkGimbal() : nullptr;
}

void GimbalControllerDiscoveryTest::_testDeviceInformationName()
{
    QVERIFY_NO_FAILURE(_startGimbalMockLink(nullptr, nullptr));

    QVERIFY_TRUE_WAIT(activeGimbal() != nullptr, TestTimeout::longMs());
    // The name comes from GIMBAL_DEVICE_INFORMATION, which is requested once discovery completes
    QVERIFY_TRUE_WAIT(activeGimbal()->deviceName() == QStringLiteral("MockVendor MockGimbal"), TestTimeout::longMs());
}

void GimbalControllerDiscoveryTest::_announceGimbal(uint8_t deviceId)
{
    const auto sysid = static_cast<uint8_t>(_vehicle->id());
    mavlink_message_t message{};

    mavlink_gimbal_manager_information_t information{};
    information.gimbal_device_id = deviceId;
    (void) mavlink_msg_gimbal_manager_information_encode(sysid, MAV_COMP_ID_AUTOPILOT1, &message, &information);
    emit _vehicle->mavlinkMessageReceived(message);

    mavlink_gimbal_manager_status_t status{};
    status.gimbal_device_id = deviceId;
    (void) mavlink_msg_gimbal_manager_status_encode(sysid, MAV_COMP_ID_AUTOPILOT1, &message, &status);
    emit _vehicle->mavlinkMessageReceived(message);

    mavlink_gimbal_device_attitude_status_t attitude{};
    attitude.q[0] = 1.0f;
    (void) mavlink_msg_gimbal_device_attitude_status_encode(sysid, deviceId, &message, &attitude);
    emit _vehicle->mavlinkMessageReceived(message);
}

void GimbalControllerDiscoveryTest::_testActiveGimbalFollowsCurrentCamera()
{
    auto& clock = useManualClock(ClockTarget::Gimbal);
    MockConfiguration* const config = new MockConfiguration(QStringLiteral("Two gimbals MockLink"));
    config->setFirmwareType(MAV_AUTOPILOT_PX4);
    config->setVehicleType(MAV_TYPE_QUADROTOR);
    config->setEnableGimbal(true);
    config->setEnableCamera(true);
    QVERIFY_NO_FAILURE(_connectMockLink([config]() -> MockLink* {
        MockLink* const link = MockLink::startMockLink(config);
        if (link) {
            link->mockLinkCamera()->setGimbalDeviceId(MAV_COMP_ID_CAMERA, MAV_COMP_ID_GIMBAL);
            link->mockLinkCamera()->setGimbalDeviceId(MAV_COMP_ID_CAMERA2, MAV_COMP_ID_GIMBAL2);
        }
        return link;
    }));
    QVERIFY(_vehicle);
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    QVERIFY_TRUE_WAIT(activeGimbal() && (cameraManager->cameraLabels().size() == 2), TestTimeout::longMs());
    const int firstCamera = static_cast<int>(cameraManager->cameraLabels().indexOf(QStringLiteral("MockCam 1")));
    const int secondCamera = 1 - firstCamera;
    const auto activeDeviceId = [this] { return activeGimbal()->deviceId()->rawValue().toInt(); };

    // The current camera's gimbal becomes the active one also when it is found after another.
    cameraManager->setCurrentCamera(secondCamera);
    QCOMPARE(activeDeviceId(), static_cast<int>(MAV_COMP_ID_GIMBAL));
    _announceGimbal(MAV_COMP_ID_GIMBAL2);
    QCOMPARE(gimbalController()->gimbals()->count(), 2);
    QCOMPARE(activeDeviceId(), static_cast<int>(MAV_COMP_ID_GIMBAL2));
    QCOMPARE(gimbalController()->gimbalLabels(), QStringList({QStringLiteral("MockCam 1"), QStringLiteral("MockCam 2")}));
    QVERIFY(!gimbalController()->hasGimbalChoice());

    cameraManager->setCurrentCamera(firstCamera);
    QCOMPARE(activeDeviceId(), static_cast<int>(MAV_COMP_ID_GIMBAL));

    // A gimbal that turns as another camera is selected is stopped, by several messages as one may get lost.
    gimbalController()->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(activeGimbal()->gimbalHaveControl(), TestTimeout::longMs());
    const std::function<void()> turns[] = {
        [this] { gimbalController()->gimbalYawStart(1); },
        [this] { gimbalController()->dragPicture(1.0f, 0.0f); },
    };
    for (const auto& turn : turns) {
        cameraManager->setCurrentCamera(firstCamera);
        turn();
        QVERIFY_TRUE_WAIT(mockGimbal()->lastSetAttitudeCommand().yawRateDegS > 0.0f, TestTimeout::mediumMs());
        const int sentBefore = mockGimbal()->lastSetAttitudeCommand().count;
        cameraManager->setCurrentCamera(secondCamera);
        QCOMPARE(activeDeviceId(), static_cast<int>(MAV_COMP_ID_GIMBAL2));
        QVERIFY(clock.advanceBy(std::chrono::milliseconds(2 * GimbalController::kStopRepeatIntervalMs)));
        QVERIFY_TRUE_WAIT(mockGimbal()->lastSetAttitudeCommand().count >= (sentBefore + 3), TestTimeout::mediumMs());
        QCOMPARE(mockGimbal()->lastSetAttitudeCommand().yawRateDegS, 0.0f);
        QCOMPARE(mockGimbal()->lastSetAttitudeCommand().deviceId, static_cast<uint8_t>(MAV_COMP_ID_GIMBAL));
    }

    // One on its way to an angle, also after a drag, is left to get there.
    cameraManager->setCurrentCamera(firstCamera);
    gimbalController()->dragPicture(1.0f, 0.0f);
    QVERIFY_TRUE_WAIT(mockGimbal()->lastSetAttitudeCommand().yawRateDegS > 0.0f, TestTimeout::mediumMs());
    gimbalController()->sendPitchBodyYaw(-30.0f, 0.0f, false);
    const int ratesSent = mockGimbal()->lastSetAttitudeCommand().count;
    cameraManager->setCurrentCamera(secondCamera);
    QVERIFY(clock.advanceBy(5 * GimbalController::kRateResend));
    TestFixtures::deliverPendingMessages(*_mockLink);
    QCOMPARE(mockGimbal()->lastSetAttitudeCommand().count, ratesSent);

    // A gimbal without a camera is left to the user to select.
    _announceGimbal(MAV_COMP_ID_GIMBAL3);
    QCOMPARE(activeDeviceId(), static_cast<int>(MAV_COMP_ID_GIMBAL2));
    QCOMPARE(gimbalController()->gimbalLabels().last(), QStringLiteral("Gimbal %1-%2").arg(MAV_COMP_ID_AUTOPILOT1).arg(MAV_COMP_ID_GIMBAL3));
    QVERIFY(gimbalController()->hasGimbalChoice());
}

void GimbalControllerDiscoveryTest::_testAutopilotAttachedGimbal()
{
    // Device ids 1-6 denote a gimbal without its own MAVLink component; all traffic comes from the manager
    QVERIFY_NO_FAILURE(_startGimbalMockLink([](MockConfiguration* config) { config->setGimbalDeviceId(kAutopilotAttachedDeviceId); }, nullptr));

    QVERIFY_TRUE_WAIT(activeGimbal() != nullptr, TestTimeout::longMs());
    Gimbal* const gimbal = activeGimbal();
    QCOMPARE(gimbal->deviceId()->rawValue().toUInt(), static_cast<uint>(kAutopilotAttachedDeviceId));
    QCOMPARE(gimbal->managerCompid()->rawValue().toUInt(), static_cast<uint>(MAV_COMP_ID_AUTOPILOT1));
    QCOMPARE(_vehicle->getFactGroup(QStringLiteral("gimbal%1%2").arg(MAV_COMP_ID_AUTOPILOT1).arg(kAutopilotAttachedDeviceId)), gimbal);

    // Attitude addressed by device id field flows through
    mockGimbal()->setAttitudeDeg(0.0f, 12.0f, 0.0f);
    mockGimbal()->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(qAbs(gimbal->absolutePitch()->rawValue().toFloat() - 12.0f) < 0.1f, TestTimeout::mediumMs());

    // Commands target the sub-device id, not a component id
    gimbalController()->acquireGimbalControl();
    QVERIFY_TRUE_WAIT(gimbal->gimbalHaveControl(), TestTimeout::longMs());
    const int count = mockGimbal()->lastPitchYawCommand().count;
    gimbalController()->sendPitchBodyYaw(-5.0f, 5.0f, false);
    QVERIFY_TRUE_WAIT(mockGimbal()->lastPitchYawCommand().count > count, TestTimeout::mediumMs());
    QCOMPARE(mockGimbal()->lastPitchYawCommand().deviceId, kAutopilotAttachedDeviceId);
}

void GimbalControllerDiscoveryTest::_testInvalidMessagesIgnored()
{
    QVERIFY_NO_FAILURE(_startGimbalMockLink(nullptr, nullptr));
    QVERIFY_TRUE_WAIT(activeGimbal() != nullptr, TestTimeout::longMs());
    Gimbal* const gimbal = activeGimbal();
    MockLinkGimbal* const mock = mockGimbal();

    // Manager information with device id 0 is a protocol violation and is logged as such
    expectLogMessage("Gimbal.GimbalController", QtWarningMsg, QRegularExpression(QStringLiteral("invalid gimbal device")));
    mock->sendGimbalManagerInformationWithDeviceId(0);
    // Status with device id 0 and attitude from an unknown component / with an out-of-range device id are dropped
    QSignalSpy pitchSpy(gimbal->absolutePitch(), &Fact::rawValueChanged);
    mock->sendGimbalManagerStatusWithDeviceId(0);
    mock->setAttitudeDeg(0.0f, 33.0f, 0.0f);
    mock->sendGimbalDeviceAttitudeStatusFrom(kUnknownGimbalCompId, 0);
    mock->sendGimbalDeviceAttitudeStatusFrom(MAV_COMP_ID_GIMBAL, kOutOfRangeDeviceId);

    // A following valid message proves the invalid ones were processed (and dropped) before it
    mock->setAttitudeDeg(0.0f, 34.0f, 0.0f);
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(qAbs(gimbal->absolutePitch()->rawValue().toFloat() - 34.0f) < 0.1f, TestTimeout::mediumMs());
    verifyExpectedLogMessage();

    for (const QList<QVariant>& args : pitchSpy) {
        QVERIFY2(qAbs(args.first().toFloat() - 33.0f) > 0.1f, "attitude from rejected message reached the gimbal");
    }
    QCOMPARE(gimbalController()->gimbals()->count(), 1);
    QCOMPARE(activeGimbal(), gimbal);
    QCOMPARE(gimbal->deviceId()->rawValue().toUInt(), static_cast<uint>(MAV_COMP_ID_GIMBAL));
}

void GimbalControllerDiscoveryTest::_testManagerInformationUnavailable_data()
{
    QTest::addColumn<MockLinkGimbal::InformationResponse>("response");

    QTest::newRow("silent") << MockLinkGimbal::InformationResponse::Silent;
    QTest::newRow("nack") << MockLinkGimbal::InformationResponse::Nack;
}

void GimbalControllerDiscoveryTest::_testManagerInformationUnavailable()
{
    QFETCH(MockLinkGimbal::InformationResponse, response);

    if (response == MockLinkGimbal::InformationResponse::Silent) {
        // Every unanswered request exhausts the command queue's resends
        ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg,
                         QRegularExpression(QStringLiteral("Giving up sending command after max retries: MAV_CMD_REQUEST_MESSAGE "
                                                           "message: GIMBAL_MANAGER_INFORMATION")));
    }

    QVERIFY_NO_FAILURE(_startGimbalMockLink(nullptr, [response](MockLinkGimbal* mock) { mock->setInformationResponse(response); }));

    // Once connected, nothing but the gimbal requests waits for an ack, and a silent gimbal lets each one time out
    const TestFixtures::MavCommandAckTimeoutFixture ackTimeout(kUnansweredAckTimeoutMs);

    // Requests are issued per heartbeat while the retry budget lasts. Each unanswered request also carries the
    // command layer's own resend attempts, so only the upper bound and the eventual stop are deterministic.
    constexpr int kCommandResends = 3;  // Vehicle command queue attempts per request
    const auto requestCount = [this]() { return _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_GIMBAL_MANAGER_INFORMATION); };

    QVERIFY_TRUE_WAIT(requestCount() >= 1, TestTimeout::longMs());

    // Without manager information no gimbal exists, so heartbeats are the only request source. Once every potential
    // manager has spent its heartbeat budget and no request is in flight, the request count is final.
    GimbalController* const controller = gimbalController();
    QVERIFY(controller);
    const auto retryBudgetSpent = [controller]() {
        if (controller->_pendingInformationRequestCompId != -1) {
            return false;
        }
        for (const auto& manager : std::as_const(controller->_potentialGimbalManagers)) {
            if (!manager.receivedGimbalManagerInformation && (manager.requestGimbalManagerInformationRetries > 0)) {
                return false;
            }
        }
        return true;
    };
    QVERIFY_TRUE_WAIT(retryBudgetSpent(), TestTimeout::longMs());
    const int lastCount = requestCount();
    QVERIFY(!QTest::qWaitFor([&]() { return requestCount() > lastCount; }, kNoNewRequestWindowMs));
    QVERIFY2(lastCount <= kManagerInfoHeartbeatRetries * kCommandResends, qPrintable(QStringLiteral("%1 requests sent").arg(lastCount)));
    if (response == MockLinkGimbal::InformationResponse::Nack) {
        QCOMPARE(lastCount, kManagerInfoHeartbeatRetries);  // immediate NACK: no command-layer resends
    }
    QVERIFY(!activeGimbal());
    QCOMPARE(gimbalController()->gimbals()->count(), 0);
}

void GimbalControllerDiscoveryTest::_testInFlightRequestKeepsRetryBudget()
{
    QVERIFY_NO_FAILURE(_startGimbalMockLink(nullptr, nullptr));

    GimbalController* const controller = gimbalController();
    QVERIFY(controller);
    const int previousPending = controller->_pendingInformationRequestCompId;
    const auto restorePending = qScopeGuard([&]() { controller->_pendingInformationRequestCompId = previousPending; });

    // Another manager's request is still in flight, so this heartbeat cannot issue a request.
    controller->_pendingInformationRequestCompId = MAV_COMP_ID_GIMBAL;
    mavlink_message_t heartbeat{};
    (void) mavlink_msg_heartbeat_pack(static_cast<uint8_t>(_vehicle->id()), kUnknownGimbalCompId, &heartbeat, MAV_TYPE_GIMBAL, MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
    controller->_handleHeartbeat(heartbeat);

    QVERIFY(controller->_potentialGimbalManagers.contains(kUnknownGimbalCompId));
    QCOMPARE(controller->_potentialGimbalManagers[kUnknownGimbalCompId].requestGimbalManagerInformationRetries, static_cast<unsigned>(kManagerInfoHeartbeatRetries));
    QCOMPARE(controller->_pendingInformationRequestCompId, static_cast<int>(MAV_COMP_ID_GIMBAL));
}

void GimbalControllerDiscoveryTest::_testStatusBeforeInformation()
{
    TestFixtures::MavCommandAckTimeoutFixture shortAckTimeout;
    // Unsolicited GIMBAL_MANAGER_STATUS before any GIMBAL_MANAGER_INFORMATION must seed the gimbal, not be dropped,
    // and discovery must still complete once information finally arrives
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Giving up sending command after max retries: "
                                                       "MAV_CMD_REQUEST_MESSAGE message: GIMBAL_MANAGER_INFORMATION")));

    QVERIFY_NO_FAILURE(_startGimbalMockLink(nullptr, [](MockLinkGimbal* mock) { mock->setInformationResponse(MockLinkGimbal::InformationResponse::Silent); }));
    MockLinkGimbal* const mock = mockGimbal();

    // Attitude for a device QGC has never heard of is dropped; status is what creates the potential gimbal.
    // Both are queued on the link ahead of any information reply, so QGC processes them first.
    mock->sendGimbalDeviceAttitudeStatusNow();
    mock->sendGimbalManagerStatusNow();
    QVERIFY(!activeGimbal());
    mock->setInformationResponse(MockLinkGimbal::InformationResponse::Accept);

    QVERIFY_TRUE_WAIT(activeGimbal() != nullptr, TestTimeout::longMs());
    Gimbal* const gimbal = activeGimbal();
    QCOMPARE(gimbalController()->gimbals()->count(), 1);
    QCOMPARE(gimbal->deviceId()->rawValue().toUInt(), static_cast<uint>(MAV_COMP_ID_GIMBAL));
    QCOMPARE(gimbal->managerCompid()->rawValue().toUInt(), static_cast<uint>(MAV_COMP_ID_AUTOPILOT1));

    mock->setAttitudeDeg(0.0f, 21.0f, 0.0f);
    mock->sendGimbalDeviceAttitudeStatusNow();
    QVERIFY_TRUE_WAIT(qAbs(gimbal->absolutePitch()->rawValue().toFloat() - 21.0f) < 0.1f, TestTimeout::mediumMs());
}

void GimbalControllerDiscoveryTest::_testStatusIntervalRetryFallback()
{
    // First four interval requests are ignored; QGC must fall back to an explicit 0.2 Hz interval and still complete
    constexpr int kIgnoredRequests = 4;
    auto& clock = useManualClock(ClockTarget::Gimbal);
    QVERIFY_NO_FAILURE(_startGimbalMockLink(nullptr, [](MockLinkGimbal* mock) { mock->setIgnoreStatusIntervalRequests(kIgnoredRequests); }));

    QVERIFY_TRUE_WAIT(!mockGimbal()->statusIntervalRequests().isEmpty(), TestTimeout::longMs());
    for (int request = 1; request <= kIgnoredRequests; ++request) {
        QCOMPARE(mockGimbal()->statusIntervalRequests().count(), request);
        QVERIFY(clock.advanceBy(GimbalController::kStatusRequestSpacing + std::chrono::milliseconds(1)));
        mockGimbal()->sendGimbalDeviceAttitudeStatusNow();
        QVERIFY_TRUE_WAIT(mockGimbal()->statusIntervalRequests().count() > request, TestTimeout::mediumMs());
    }
    QVERIFY_TRUE_WAIT(activeGimbal(), TestTimeout::mediumMs());

    const QList<int> requests = mockGimbal()->statusIntervalRequests();
    QVERIFY2(requests.count() > kIgnoredRequests, qPrintable(QStringLiteral("only %1 interval requests").arg(requests.count())));
    QVERIFY(requests.count() <= kStatusIntervalRetries);
    for (int i = 0; i < kIgnoredRequests; ++i) {
        QCOMPARE(requests[i], 0);  // default rate
    }
    QCOMPARE(requests[kIgnoredRequests], kStatusIntervalFallbackUs);
}

UT_REGISTER_TEST(GimbalControllerDiscoveryTest)
