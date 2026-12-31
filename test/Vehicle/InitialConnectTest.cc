#include "InitialConnectTest.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "ComponentInformationManager.h"
#include "Fixtures/VehicleTime.h"
#include "GeoFenceManager.h"
#include "MavlinkSettings.h"
#include "MissionManager.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MockLinkFTP.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "PlanManager.h"
#include "RallyPointManager.h"
#include "SettingsManager.h"
#include "StandardModes.h"
#include "UnitTest.h"
#include "Vehicle.h"

namespace {

class InitialPlanEvents : public QObject
{
public:
    InitialPlanEvents()
    {
        // Subscribe before initial connect can finish and the vehicle becomes active.
        connect(MultiVehicleManager::instance(), &MultiVehicleManager::vehicleAdded, this, [this](Vehicle* vehicle) {
            QVERIFY(vehicle);
            connect(vehicle->missionManager(), &MissionManager::newMissionItemsAvailable, this, [this]() { _events << "mission"; });
            connect(vehicle->geoFenceManager(), &GeoFenceManager::loadComplete, this, [this]() { _events << "fence"; });
            connect(vehicle->rallyPointManager(), &RallyPointManager::loadComplete, this, [this]() { _events << "rally"; });
            connect(vehicle, &Vehicle::initialPlanRequestCompleteChanged, this, [this, vehicle](bool complete) {
                QVERIFY(complete);
                QVERIFY(vehicle->initialPlanRequestComplete());
                _events << "planReady";
            });
            connect(vehicle, &Vehicle::initialConnectComplete, this, [this]() { _events << "connected"; });
        });
    }

    void verify(QStringList expectedLoads) const
    {
        expectedLoads << "planReady" << "connected";
        QCOMPARE(_events.join(u','), expectedLoads.join(u','));
    }

private:
    QStringList _events;
};

void verifyManualRallyLoad(Vehicle& vehicle)
{
    auto* const manager = vehicle.rallyPointManager();
    QVERIFY(manager);
    const bool alreadyComplete = vehicle.initialPlanRequestComplete();
    QSignalSpy planCompleteSpy(&vehicle, &Vehicle::initialPlanRequestCompleteChanged);
    QSignalSpy rallyLoadCompleteSpy(manager, &RallyPointManager::loadComplete);

    manager->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!rallyLoadCompleteSpy.isEmpty(), TestTimeout::longMs());
    QVERIFY(vehicle.initialPlanRequestComplete());
    QCOMPARE(planCompleteSpy.count(), alreadyComplete ? 0 : 1);
    if (!alreadyComplete) {
        QVERIFY(planCompleteSpy.first().first().toBool());
    }
}

void expirePlanRequests(ManualScheduler& clock, MockLink& link, const QList<MAV_MISSION_TYPE>& blockedPlans)
{
    for (const auto type : blockedPlans) {
        const auto received = [&link, type]() {
            link.waitForWorkerIdle();
            return link.receivedMissionRequestListCount(type);
        };
        for (int attempt = 1; attempt <= PlanManager::_maxRetryCount + 1; ++attempt) {
            QTRY_COMPARE_WITH_TIMEOUT(received(), attempt, TestTimeout::mediumMs());
            QVERIFY(clock.advanceToNext(PlanManager::kAckTimeout));
        }
    }
    TestFixtures::deliverPendingMessages(link);
    for (const auto type : {MAV_MISSION_TYPE_MISSION, MAV_MISSION_TYPE_FENCE, MAV_MISSION_TYPE_RALLY}) {
        QCOMPARE(link.receivedMissionRequestListCount(type), blockedPlans.contains(type) ? PlanManager::_maxRetryCount + 1 : 1);
    }
    QCOMPARE(clock.pendingCount(), 0);
}

MockConfiguration* px4Configuration(const QString& name)
{
    auto* const mockConfig = new MockConfiguration(name);
    mockConfig->setFirmwareType(MAV_AUTOPILOT_PX4);
    mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
    return mockConfig;
}

}  // namespace

void InitialConnectTest::_performTestCases_data()
{
    QTest::addColumn<int>("failureMode");
    QTest::addColumn<QString>("failureModeStr");

    static const struct TestCase_s
    {
        MockConfiguration::FailureMode_t failureMode;
        const char* failureModeStr;
    } rgTestCases[] = {
        {MockConfiguration::FailNone, "No failures"},
        {MockConfiguration::FailInitialConnectRequestMessageAutopilotVersionFailure, "REQUEST_MESSAGE:AUTOPILOT_VERSION returns failure"},
        {MockConfiguration::FailInitialConnectRequestMessageAutopilotVersionLost, "REQUEST_MESSAGE:AUTOPILOT_VERSION success, AUTOPILOT_VERSION never sent"},
    };

    int i = 0;
    for (const auto& testCase : rgTestCases) {
        QTest::addRow("case_%d", i) << static_cast<int>(testCase.failureMode) << QString::fromLatin1(testCase.failureModeStr);
        ++i;
    }
}

void InitialConnectTest::_performTestCases()
{
    QFETCH(int, failureMode);
    QFETCH(QString, failureModeStr);
    TEST_DEBUG(QStringLiteral("Testing case failure mode: %1").arg(failureModeStr));
    if (failureMode != static_cast<int>(MockConfiguration::FailNone)) {
        // AUTOPILOT_VERSION failure rows exhaust request-message retries.
        ignoreLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
        expectAppMessage(QRegularExpression("Unable to determine the firmware version"));
    }
    const auto mode = static_cast<MockConfiguration::FailureMode_t>(failureMode);
    if (mode == MockConfiguration::FailInitialConnectRequestMessageAutopilotVersionLost) {
        auto& clock = useManualClock(ClockTarget::Commands);
        QVERIFY_NO_FAILURE(_connectMockLink([mode] { return MockLink::startPX4MockLink(MockConfiguration::OptionNone, mode); }, WaitFor::Vehicle));
        // Each request is acknowledged, but the version message never arrives. Initial connect retries once.
        for (int attempt = 1; attempt <= 2; ++attempt) {
            QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_AUTOPILOT_VERSION) == attempt, TestTimeout::mediumMs());
            QVERIFY(TestFixtures::expireMessageWait(clock, *_vehicle));
        }
        QVERIFY(waitForInitialConnect());
    } else {
        QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4, mode));
    }
    if (failureMode != static_cast<int>(MockConfiguration::FailNone)) {
        verifyExpectedLogMessage();
    }
}

void InitialConnectTest::_boardVendorProductId()
{
    auto* mockConfig = px4Configuration(QStringLiteral("BoardVendorProductMock"));
    const uint16_t mockVendor = 1234;
    const uint16_t mockProduct = 5678;
    mockConfig->setBoardVendorProduct(mockVendor, mockProduct);
    const QVersionNumber version(1, 17, 3);
    mockConfig->setFirmwareVersion(version);
    QVERIFY_NO_FAILURE(_connectMockLink([mockConfig] { return MockLink::startMockLink(mockConfig); }));
    QCOMPARE(_vehicle->firmwareBoardVendorId(), mockVendor);
    QCOMPARE(_vehicle->firmwareBoardProductId(), mockProduct);
    QCOMPARE(QVersionNumber(_vehicle->firmwareMajorVersion(), _vehicle->firmwareMinorVersion(), _vehicle->firmwarePatchVersion()), version);
    QCOMPARE(_vehicle->firmwareVersionType(), FIRMWARE_VERSION_TYPE_OFFICIAL);
    QCOMPARE(_vehicle->gitHash(), QStringLiteral("0000000000000000"));
}

void InitialConnectTest::_unsupportedFirmwareWarnsAndConnects_data()
{
    QTest::addColumn<QVersionNumber>("version");
    QTest::addColumn<QString>("expectedWarning");

    QTest::newRow("below minimum") << QVersionNumber(1, 13, 3) << QStringLiteral("running firmware version 1\\.13\\.3");
    QTest::newRow("reported as zero") << QVersionNumber(0, 0, 0) << QStringLiteral("Unable to determine the firmware version");
}

void InitialConnectTest::_unsupportedFirmwareWarnsAndConnects()
{
    QFETCH(QVersionNumber, version);
    QFETCH(QString, expectedWarning);

    auto* mockConfig = px4Configuration(QStringLiteral("UnsupportedFirmwareMock"));
    mockConfig->setFirmwareVersion(version);

    expectAppMessage(QRegularExpression(expectedWarning));
    QVERIFY_NO_FAILURE(_connectMockLink([mockConfig] { return MockLink::startMockLink(mockConfig); }));
    verifyExpectedLogMessage();
    QVERIFY(_vehicle->parameterManager()->parametersReady());
}

void InitialConnectTest::_progressTracking()
{
    QList<float> progressValues;
    QObject observer;
    // The queued connection sequence can finish before the new vehicle becomes active.
    connect(MultiVehicleManager::instance(), &MultiVehicleManager::vehicleAdded, &observer, [&](Vehicle* vehicle) {
        QVERIFY(vehicle);
        QVERIFY(!vehicle->isInitialConnectComplete());
        connect(vehicle, &Vehicle::loadProgressChanged, &observer, [&progressValues](float progress) { progressValues.append(progress); });
    });

    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4));

    QVERIFY(_vehicle);
    QVERIFY(_vehicle->capabilitiesKnown());
    QVERIFY(_vehicle->isInitialConnectComplete());
    QVERIFY2(!progressValues.isEmpty(), "No progress updates were emitted");

    bool foundIntermediate = false;
    float maxProgress = 0.0f;

    for (const float progress : progressValues) {
        QVERIFY2(progress >= 0.0f && progress <= 1.0f, qPrintable(QStringLiteral("Progress out of bounds: %1").arg(progress)));
        if (progress > 0.0f && progress < 1.0f) {
            foundIntermediate = true;
        }
        maxProgress = qMax(maxProgress, progress);
    }

    QVERIFY2(foundIntermediate, "No intermediate progress values were seen");
    QVERIFY2(maxProgress >= 0.8f, qPrintable(QStringLiteral("Peak progress too low: %1").arg(maxProgress)));
}

void InitialConnectTest::_genericAutopilotVersionFailureSkipsUnsupportedPlanTypes()
{
    // AUTOPILOT_VERSION failure exhausts request-message retries; generic firmware has no metadata source.
    ignoreLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    InitialPlanEvents plans;
    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_GENERIC, MockConfiguration::FailInitialConnectRequestMessageAutopilotVersionFailure));

    QVERIFY(_vehicle);
    QVERIFY(_vehicle->isInitialConnectComplete());
    QVERIFY(_vehicle->capabilitiesKnown());

    const uint64_t capabilityBits = _vehicle->capabilityBits();
    QVERIFY((capabilityBits & MAV_PROTOCOL_CAPABILITY_MISSION_FENCE) == 0);
    QVERIFY((capabilityBits & MAV_PROTOCOL_CAPABILITY_MISSION_RALLY) == 0);

    auto* geoFenceManager = _vehicle->geoFenceManager();
    auto* rallyPointManager = _vehicle->rallyPointManager();
    QVERIFY(geoFenceManager);
    QVERIFY(rallyPointManager);
    QVERIFY(!geoFenceManager->supported());
    QVERIFY(!rallyPointManager->supported());
    QCOMPARE(_mockLink->receivedMissionRequestListCount(MAV_MISSION_TYPE_FENCE), 0);
    QCOMPARE(_mockLink->receivedMissionRequestListCount(MAV_MISSION_TYPE_RALLY), 0);
    plans.verify({"mission"});
}

void InitialConnectTest::_multipleReconnects()
{
    for (int i = 0; i < 3; ++i) {
        const MAV_AUTOPILOT autopilot = (i % 2 == 0) ? MAV_AUTOPILOT_PX4 : MAV_AUTOPILOT_ARDUPILOTMEGA;
        QVERIFY_NO_FAILURE(_connectMockLink(autopilot));
        QVERIFY(_vehicle);
        QVERIFY(_vehicle->isInitialConnectComplete());
        _disconnectMockLink();
        QVERIFY(!MultiVehicleManager::instance()->activeVehicle());
    }
}

void InitialConnectTest::_rallyFailurePathDoesNotLeakCompletionHandler()
{
    // Injected rally read failure pops a transfer-failed app message.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("Rally Point transfer failed"));
    ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("Rally Point transfer failed"));
    auto& clock = useManualClock(ClockTarget::Plans);
    auto* mockConfig = px4Configuration(QStringLiteral("RallyTimeoutMock"));

    const QList<MAV_MISSION_TYPE> blockedPlans{MAV_MISSION_TYPE_RALLY};
    const auto start = [&]() {
        MockLink* const link = MockLink::startMockLink(mockConfig);
        if (link) {
            link->setBlockedPlanLists(blockedPlans);
        }
        return link;
    };
    InitialPlanEvents plans;
    QVERIFY_NO_FAILURE(_connectMockLink(start, WaitFor::Vehicle));
    QVERIFY_NO_FAILURE(expirePlanRequests(clock, *_mockLink, blockedPlans));
    QVERIFY(waitForInitialConnect());
    QVERIFY_NO_FAILURE(plans.verify({"mission", "fence", "rally"}));

    // A leaked initial-connect completion handler would re-fire on this manual reload.
    _mockLink->setBlockedPlanLists({});
    verifyManualRallyLoad(*_vehicle);
}

void InitialConnectTest::_manualRallyLoadCompletesPlanOnceWithoutInitialConnect()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(!_vehicle->initialPlanRequestComplete());
    QVERIFY_NO_FAILURE(verifyManualRallyLoad(*_vehicle));
    verifyManualRallyLoad(*_vehicle);
}

void InitialConnectTest::_subsystemFailureFallsThrough_data()
{
    QTest::addColumn<QList<uint32_t>>("blockedMessageIds");
    QTest::addColumn<int>("configFailureMode");
    QTest::addColumn<QList<MAV_MISSION_TYPE>>("blockedPlans");
    QTest::addColumn<bool>("expectParametersReady");

    const auto normal = static_cast<int>(MockConfiguration::FailNone);
    const QList<MAV_MISSION_TYPE> noPlans;
    QTest::addRow("StandardModes") << QList<uint32_t>{MAVLINK_MSG_ID_AVAILABLE_MODES} << normal << noPlans << true;
    QTest::addRow("CompInfo") << QList<uint32_t>{MAVLINK_MSG_ID_COMPONENT_METADATA} << normal << noPlans << true;
    QTest::addRow("Parameters") << QList<uint32_t>{} << static_cast<int>(MockConfiguration::FailParamNoResponseToRequestList) << noPlans << false;
    QTest::addRow("Mission") << QList<uint32_t>{} << normal << QList<MAV_MISSION_TYPE>{MAV_MISSION_TYPE_MISSION, MAV_MISSION_TYPE_FENCE, MAV_MISSION_TYPE_RALLY} << true;
    QTest::addRow("GeoFence") << QList<uint32_t>{} << normal << QList<MAV_MISSION_TYPE>{MAV_MISSION_TYPE_FENCE, MAV_MISSION_TYPE_RALLY} << true;
}

void InitialConnectTest::_subsystemFailureFallsThrough()
{
    QFETCH(QList<uint32_t>, blockedMessageIds);
    QFETCH(int, configFailureMode);
    QFETCH(QList<MAV_MISSION_TYPE>, blockedPlans);
    QFETCH(bool, expectParametersReady);

    const bool blockParameters = configFailureMode == static_cast<int>(MockConfiguration::FailParamNoResponseToRequestList);
    ManualScheduler* clock = nullptr;
    if (!blockedMessageIds.isEmpty()) {
        clock = &useManualClock(ClockTarget::Commands);
    } else if (blockParameters) {
        clock = &useManualClock(ClockTarget::Parameters);
    } else if (!blockedPlans.isEmpty()) {
        clock = &useManualClock(ClockTarget::Plans);
    }

    // Per-row expected noise from the injected subsystem failure.
    if (blockedMessageIds.contains(MAVLINK_MSG_ID_AVAILABLE_MODES) || blockedMessageIds.contains(MAVLINK_MSG_ID_COMPONENT_METADATA)) {
        ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));
    }
    if (blockedMessageIds.contains(MAVLINK_MSG_ID_AVAILABLE_MODES)) {
        ignoreLogMessage("Vehicle.StandardModes", QtWarningMsg, QRegularExpression("Failed to retrieve available modes"));
    }
    if (blockedMessageIds.contains(MAVLINK_MSG_ID_COMPONENT_METADATA)) {
        ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    }
    if (blockParameters) {
        ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("did not respond to request for parameters"));
        ignoreLogMessage("FactSystem.ParameterManager", QtWarningMsg, QRegularExpression("did not respond to request for parameters"));
    }
    if (!blockedPlans.isEmpty()) {
        ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("transfer failed"));
        ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("transfer failed"));
    }

    auto* mockConfig = px4Configuration(QStringLiteral("TimeoutFallthroughMock"));
    if (configFailureMode != static_cast<int>(MockConfiguration::FailNone)) {
        mockConfig->setFailureMode(static_cast<MockConfiguration::FailureMode_t>(configFailureMode));
    }

    const auto start = [&]() -> MockLink* {
        MockLink* const link = MockLink::startMockLink(mockConfig);
        if (!link) {
            return nullptr;
        }
        for (const uint32_t messageId : blockedMessageIds) {
            link->setRequestMessageNoResponse(messageId);
        }
        if (blockParameters) {
            link->mockLinkFTP()->setParamPckEnabled(false);
        }
        link->setBlockedPlanLists(blockedPlans);
        return link;
    };
    QVERIFY_NO_FAILURE(_connectMockLink(start, WaitFor::Vehicle));

    for (const uint32_t messageId : blockedMessageIds) {
        QVERIFY(TestFixtures::expireAckWindows(
            *clock, *_mockLink, MavCommandQueue::kMaxRetryCount, [&] { return _mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, messageId); }));
    }
    if (blockParameters) {
        QVERIFY(TestFixtures::expireParameterListRequests(*clock, *_mockLink));
    }

    if (!blockedPlans.isEmpty()) {
        QVERIFY_NO_FAILURE(expirePlanRequests(*clock, *_mockLink, blockedPlans));
    }
    QVERIFY(waitForInitialConnect());
    QCOMPARE(_vehicle->parameterManager()->parametersReady(), expectParametersReady);
    QVERIFY(_vehicle->initialPlanRequestComplete());
}

void InitialConnectTest::_stateRunMatrix_data()
{
    QTest::addColumn<bool>("highLatency");
    QTest::addColumn<bool>("logReplay");
    QTest::addColumn<bool>("armed");
    QTest::addColumn<bool>("expectAutopilotVersionRequest");
    QTest::addColumn<bool>("expectAvailableModesRequest");
    QTest::addColumn<bool>("expectParamRequest");
    QTest::addColumn<bool>("expectHashCheckOnly");
    QTest::addColumn<bool>("expectPlanRequestListTraffic");
    QTest::addColumn<bool>("expectParameterDownloadSkipped");

    // Matrix reference for generated rows and expected request behavior.
    //
    // Armed (PX4): tries cache-only hash check; cache miss advances without params.
    // Armed rows enable noInitialDownloadWhenArmed + startArmed.

    for (int bits = 0; bits < 4; ++bits) {
        const bool highLatency = bits & 0x1;
        const bool logReplay = false;
        const bool armed = bits & 0x2;
        const bool skipForLinkType = highLatency || logReplay;

        const bool expectAutopilotVersionRequest = !skipForLinkType;
        const bool expectAvailableModesRequest = true;
        const bool expectParamRequest = !skipForLinkType && !armed;
        const bool expectHashCheckOnly = !skipForLinkType && armed;
        const bool expectPlanRequestListTraffic = !skipForLinkType && !armed;
        const bool expectParameterDownloadSkipped = armed;

        QTest::addRow("HL_%d_LR_%d_Armed_%d", highLatency ? 1 : 0, logReplay ? 1 : 0, armed ? 1 : 0)
            << highLatency << logReplay << armed << expectAutopilotVersionRequest << expectAvailableModesRequest << expectParamRequest << expectHashCheckOnly
            << expectPlanRequestListTraffic << expectParameterDownloadSkipped;
    }
}

void InitialConnectTest::_stateRunMatrix()
{
    QFETCH(bool, highLatency);
    QFETCH(bool, logReplay);
    QFETCH(bool, armed);
    QFETCH(bool, expectAutopilotVersionRequest);
    QFETCH(bool, expectAvailableModesRequest);
    QFETCH(bool, expectParamRequest);
    QFETCH(bool, expectHashCheckOnly);
    QFETCH(bool, expectPlanRequestListTraffic);
    QFETCH(bool, expectParameterDownloadSkipped);

    // Effective skip path in InitialConnectStateMachine is (isHighLatency || isLogReplay)
    const bool skipForLinkType = highLatency || logReplay;

    if (skipForLinkType) {
        // High-latency/log-replay links cannot fetch component metadata.
        ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    }

    // Enable noInitialDownloadWhenArmed setting for armed rows
    auto* noInitialDownloadWhenArmed = SettingsManager::instance()->mavlinkSettings()->noInitialDownloadWhenArmed();
    noInitialDownloadWhenArmed->setRawValue(armed);

    auto* mockConfig = px4Configuration(QStringLiteral("StateRunMatrixMock"));
    mockConfig->setHighLatency(skipForLinkType);
    mockConfig->setStartArmed(armed);

    InitialPlanEvents plans;
    QVERIFY_NO_FAILURE(_connectMockLink([mockConfig] { return MockLink::startMockLink(mockConfig); }));

    const int autopilotVersionReqCount = _mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_AUTOPILOT_VERSION);
    const int availableModesReqCount = _mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_AVAILABLE_MODES);

    // AutopilotVersion expectation is matrix-driven.
    QCOMPARE(autopilotVersionReqCount > 0, expectAutopilotVersionRequest);

    // StandardModes expectation is matrix-driven.
    QCOMPARE(availableModesReqCount > 0, expectAvailableModesRequest);

    // parameterDownloadSkipped flag: true when params were intentionally not downloaded
    QCOMPARE(_vehicle->parameterManager()->parameterDownloadSkipped(), expectParameterDownloadSkipped);

    // Parameters: skipped when armed (with setting enabled) or on HL/LR links.
    // PX4 starts every download with _HASH_CHECK; armed only tries the cache.
    if (expectParamRequest) {
        QVERIFY2(_mockLink->hashCheckRequestCount() > 0, "Expected _HASH_CHECK request");
    } else if (expectHashCheckOnly) {
        QVERIFY2(_mockLink->hashCheckRequestCount() > 0, "Expected _HASH_CHECK request in cache-only mode");
        // No cache file in test env → cache miss → params not ready
        QVERIFY(!_vehicle->parameterManager()->parametersReady());
    }
    if (!armed) {
        // When not armed, params are either loaded normally or via HL/LR internal path
        QVERIFY(_vehicle->parameterManager()->parametersReady());
    }

    if (expectPlanRequestListTraffic) {
        for (const auto type : {MAV_MISSION_TYPE_MISSION, MAV_MISSION_TYPE_FENCE, MAV_MISSION_TYPE_RALLY}) {
            QVERIFY(_mockLink->receivedMissionRequestListCount(type) > 0);
        }
        plans.verify({"mission", "fence", "rally"});
    } else {
        QCOMPARE(_mockLink->receivedMavlinkMessageCount(MAVLINK_MSG_ID_MISSION_REQUEST_LIST), 0);
        plans.verify({});
    }
}

UT_REGISTER_TEST(InitialConnectTest)
