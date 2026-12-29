#include "InitialConnectTest.h"

#include <memory>
#include <optional>

#include <QtCore/QRegularExpression>
#include <QtCore/qscopeguard.h>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "ComponentInformationManager.h"
#include "Fixtures/VehicleTime.h"
#include "GeoFenceManager.h"
#include "LinkManager.h"
#include "MAVLinkProtocol.h"
#include "MavlinkSettings.h"
#include "MissionManager.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MockLinkFTP.h"
#include "MockLinkMissionItemHandler.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "RallyPointManager.h"
#include "SettingsManager.h"
#include "StandardModes.h"
#include "UnitTest.h"
#include "Vehicle.h"

bool InitialConnectTest::_startPX4MockLink(MockConfiguration* mockConfig)
{
    mockConfig->setFirmwareType(MAV_AUTOPILOT_PX4);
    mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
    mockConfig->setDynamic(true);

    LinkManager* const linkManager = LinkManager::instance();
    linkManager->setConnectionsAllowed();
    SharedLinkConfigurationPtr linkConfig = linkManager->addConfiguration(mockConfig);
    if (MultiVehicleManager::instance()->activeVehicle() || !linkManager->createConnectedLink(linkConfig)) {
        return false;
    }

    _mockLink = qobject_cast<MockLink*>(linkConfig->link());
    return _mockLink != nullptr;
}

bool InitialConnectTest::_waitForActiveVehicle()
{
    const bool vehicleActive = QTest::qWaitFor([] { return MultiVehicleManager::instance()->activeVehicle() != nullptr; }, TestTimeout::longMs());
    _vehicle = MultiVehicleManager::instance()->activeVehicle();
    return vehicleActive && _vehicle;
}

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
    _disconnectMockLink();
}

void InitialConnectTest::_boardVendorProductId()
{
    LinkManager::instance()->setConnectionsAllowed();

    auto* mvm = MultiVehicleManager::instance();
    QSignalSpy activeVehicleSpy{mvm, &MultiVehicleManager::activeVehicleChanged};
    auto mockConfig = std::make_shared<MockConfiguration>(QString{"MockLink"});
    const uint16_t mockVendor = 1234;
    const uint16_t mockProduct = 5678;
    mockConfig->setBoardVendorProduct(mockVendor, mockProduct);
    SharedLinkConfigurationPtr linkConfig = mockConfig;
    LinkManager::instance()->createConnectedLink(linkConfig);
    QTRY_VERIFY_WITH_TIMEOUT(!activeVehicleSpy.isEmpty(), TestTimeout::mediumMs());
    auto* vehicle = mvm->activeVehicle();
    QVERIFY(vehicle);
    QSignalSpy initialConnectCompleteSpy{vehicle, &Vehicle::initialConnectComplete};
    // Both ends of mocklink (and the initial connect state machine?) operate on
    // a different thread. The initial connection may already be complete.
    QVERIFY_TRUE_WAIT(initialConnectCompleteSpy.count() > 0 || vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    QCOMPARE(vehicle->firmwareBoardVendorId(), mockVendor);
    QCOMPARE(vehicle->firmwareBoardProductId(), mockProduct);
    QSignalSpy vehicleRemovedSpy{mvm, &MultiVehicleManager::activeVehicleChanged};
    LinkManager::instance()->disconnectAll();
    QTRY_VERIFY_WITH_TIMEOUT(!vehicleRemovedSpy.isEmpty(), TestTimeout::mediumMs());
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

    auto* mockConfig = new MockConfiguration(QStringLiteral("UnsupportedFirmwareMock"));
    mockConfig->setFirmwareVersion(version);

    expectAppMessage(QRegularExpression(expectedWarning));
    QVERIFY(_startPX4MockLink(mockConfig));

    QVERIFY(_waitForActiveVehicle());
    QVERIFY(waitForInitialConnect());
    verifyExpectedLogMessage();
    QVERIFY(_vehicle->parameterManager()->parametersReady());

    _disconnectMockLink();
}

void InitialConnectTest::_notCompleteUntilSequenceFinishes()
{
    // vehicleAdded is emitted from the Vehicle creation call stack, before the queued state machine start runs.
    std::optional<bool> completeWhenAdded;
    const QMetaObject::Connection addedConnection = connect(
        MultiVehicleManager::instance(), &MultiVehicleManager::vehicleAdded, this,
        [&completeWhenAdded](Vehicle* vehicle) { completeWhenAdded = vehicle->isInitialConnectComplete(); }, Qt::DirectConnection);
    const auto disconnectAdded = qScopeGuard([addedConnection]() { disconnect(addedConnection); });

    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4));

    QVERIFY(completeWhenAdded.has_value());
    QVERIFY(!completeWhenAdded.value());
    QVERIFY(_vehicle->capabilitiesKnown());
    QVERIFY(_vehicle->isInitialConnectComplete());

    _disconnectMockLink();
}

void InitialConnectTest::_progressTracking()
{
    QList<float> progressValues;

    QMetaObject::Connection progressConnection = connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, [&progressValues](Vehicle* vehicle) {
        if (!vehicle) {
            return;
        }
        connect(vehicle, &Vehicle::loadProgressChanged, vehicle, [&progressValues](float progress) { progressValues.append(progress); });
    });

    _connectMockLink(MAV_AUTOPILOT_PX4);

    disconnect(progressConnection);

    QVERIFY(_vehicle);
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

    _disconnectMockLink();
}

void InitialConnectTest::_highLatencySkipsPlanRequests()
{
    // High-latency links cannot fetch component metadata.
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    auto* mockConfig = new MockConfiguration(QStringLiteral("HighLatencyMock"));
    mockConfig->setHighLatency(true);

    QVERIFY(_startPX4MockLink(mockConfig));
    _mockLink->clearReceivedMavlinkMessageCounts();

    QVERIFY(_waitForActiveVehicle());

    QVERIFY(waitForInitialConnect());
    QVERIFY(_vehicle->initialPlanRequestComplete());
    QCOMPARE(_mockLink->receivedMavlinkMessageCount(MAVLINK_MSG_ID_MISSION_REQUEST_LIST), 0);

    _disconnectMockLink();
}

void InitialConnectTest::_genericAutopilotVersionFailureSkipsUnsupportedPlanTypes()
{
    // AUTOPILOT_VERSION failure exhausts request-message retries; generic firmware has no metadata source.
    ignoreLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
    ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg, QRegularExpression("failed to load metadata"));
    _connectMockLink(MAV_AUTOPILOT_GENERIC, MockConfiguration::FailInitialConnectRequestMessageAutopilotVersionFailure);

    QVERIFY(_vehicle);
    QVERIFY(_vehicle->isInitialConnectComplete());
    QVERIFY(_vehicle->capabilitiesKnown());

    const uint64_t capabilityBits = _vehicle->capabilityBits();
    QVERIFY((capabilityBits & MAV_PROTOCOL_CAPABILITY_MISSION_FENCE) == 0);
    QVERIFY((capabilityBits & MAV_PROTOCOL_CAPABILITY_MISSION_RALLY) == 0);

    auto* geoFenceManager = _vehicle->findChild<GeoFenceManager*>();
    auto* rallyPointManager = _vehicle->findChild<RallyPointManager*>();
    QVERIFY(geoFenceManager);
    QVERIFY(rallyPointManager);
    QVERIFY(!geoFenceManager->supported());
    QVERIFY(!rallyPointManager->supported());
    QVERIFY(_vehicle->initialPlanRequestComplete());

    _disconnectMockLink();
}

void InitialConnectTest::_multipleReconnects()
{
    for (int i = 0; i < 3; ++i) {
        const MAV_AUTOPILOT autopilot = (i % 2 == 0) ? MAV_AUTOPILOT_PX4 : MAV_AUTOPILOT_ARDUPILOTMEGA;
        _connectMockLink(autopilot);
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
    auto* mockConfig = new MockConfiguration(QStringLiteral("RallyTimeoutMock"));

    QVERIFY(_startPX4MockLink(mockConfig));

    QVERIFY(_waitForActiveVehicle());

    auto* geoFenceManager = _vehicle->findChild<GeoFenceManager*>();
    auto* rallyPointManager = _vehicle->findChild<RallyPointManager*>();
    QVERIFY(geoFenceManager);
    QVERIFY(rallyPointManager);

    connect(geoFenceManager, &GeoFenceManager::loadComplete, this,
            [this]() { _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailReadRequestListNoResponse, MAV_MISSION_ACCEPTED); });

    // Rally read fails internally (PlanManager exhausts retries) but still signals
    // loadComplete, so initial connect completes with the plan request marked complete.
    QVERIFY(waitForInitialConnect());
    QVERIFY(_vehicle->initialPlanRequestComplete());

    _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailNone, MAV_MISSION_ACCEPTED);

    // A leaked initial-connect completion handler would re-fire on this manual reload.
    QSignalSpy planCompleteSpy{_vehicle, &Vehicle::initialPlanRequestCompleteChanged};
    QSignalSpy rallyLoadCompleteSpy{rallyPointManager, &RallyPointManager::loadComplete};

    rallyPointManager->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!rallyLoadCompleteSpy.isEmpty(), TestTimeout::longMs());
    QCOMPARE(planCompleteSpy.count(), 0);

    _disconnectMockLink();
}

void InitialConnectTest::_subsystemFailureFallsThrough_data()
{
    QTest::addColumn<QList<uint32_t>>("blockedMessageIds");
    QTest::addColumn<int>("configFailureMode");
    QTest::addColumn<bool>("blockMissionProtocolImmediately");
    QTest::addColumn<bool>("blockMissionProtocolAfterMissionLoad");
    QTest::addColumn<bool>("expectParametersReady");

    // Each state's underlying subsystem must handle its own timeouts/retries and
    // always signal completion, so initial connect finishes without outer timeouts.
    // +----------------+-------------------+---------+
    // | State          | Failure Injection | Params? |
    // +----------------+-------------------+---------+
    // | StandardModes  | Block AVAIL_MODES | Yes     |
    // | CompInfo       | Block COMP_META   | Yes     |
    // | Parameters     | No param response | No      |
    // | Mission        | Block mission req | Yes     |
    // | GeoFence       | Block after msn   | Yes     |
    // +----------------+-------------------+---------+

    QTest::addRow("StandardModes") << QList<uint32_t>{MAVLINK_MSG_ID_AVAILABLE_MODES} << static_cast<int>(MockConfiguration::FailNone) << false << false << true;

    QTest::addRow("CompInfo") << QList<uint32_t>{MAVLINK_MSG_ID_COMPONENT_METADATA} << static_cast<int>(MockConfiguration::FailNone) << false << false << true;

    QTest::addRow("Parameters") << QList<uint32_t>{} << static_cast<int>(MockConfiguration::FailParamNoResponseToRequestList) << false << false << false;

    QTest::addRow("Mission") << QList<uint32_t>{} << static_cast<int>(MockConfiguration::FailNone) << true << false << true;

    QTest::addRow("GeoFence") << QList<uint32_t>{} << static_cast<int>(MockConfiguration::FailNone) << false << true << true;
}

void InitialConnectTest::_subsystemFailureFallsThrough()
{
    QFETCH(QList<uint32_t>, blockedMessageIds);
    QFETCH(int, configFailureMode);
    QFETCH(bool, blockMissionProtocolImmediately);
    QFETCH(bool, blockMissionProtocolAfterMissionLoad);
    QFETCH(bool, expectParametersReady);

    const bool blockParameters = configFailureMode == static_cast<int>(MockConfiguration::FailParamNoResponseToRequestList);
    ManualScheduler* clock = nullptr;
    if (!blockedMessageIds.isEmpty()) {
        clock = &useManualClock(ClockTarget::Commands);
    } else if (blockParameters) {
        clock = &useManualClock(ClockTarget::Parameters);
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
    if (blockMissionProtocolImmediately || blockMissionProtocolAfterMissionLoad) {
        ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("transfer failed"));
        ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("transfer failed"));
    }

    auto* mockConfig = new MockConfiguration(QStringLiteral("TimeoutFallthroughMock"));
    if (configFailureMode != static_cast<int>(MockConfiguration::FailNone)) {
        mockConfig->setFailureMode(static_cast<MockConfiguration::FailureMode_t>(configFailureMode));
    }

    QVERIFY(_startPX4MockLink(mockConfig));

    for (const uint32_t messageId : blockedMessageIds) {
        _mockLink->setRequestMessageNoResponse(messageId);
    }

    if (blockParameters) {
        _mockLink->mockLinkFTP()->setParamPckEnabled(false);
    }

    if (blockMissionProtocolImmediately) {
        _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailReadRequestListNoResponse, MAV_MISSION_ACCEPTED);
    }

    QVERIFY(_waitForActiveVehicle());

    for (const uint32_t messageId : blockedMessageIds) {
        QVERIFY(TestFixtures::expireAckWindows(
            *clock, *_mockLink, MavCommandQueue::kMaxRetryCount, [&] { return _mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, messageId); }));
    }
    if (blockParameters) {
        QVERIFY(TestFixtures::expireParameterListRequests(*clock, *_mockLink));
    }

    if (blockMissionProtocolAfterMissionLoad) {
        auto* missionManager = _vehicle->findChild<MissionManager*>();
        QVERIFY(missionManager);
        connect(missionManager, &MissionManager::newMissionItemsAvailable, this,
                [this]() { _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailReadRequestListNoResponse, MAV_MISSION_ACCEPTED); });
    }

    QVERIFY(waitForInitialConnect());
    QCOMPARE(_vehicle->parameterManager()->parametersReady(), expectParametersReady);
    QVERIFY(_vehicle->initialPlanRequestComplete());

    _disconnectMockLink();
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

    auto* mockConfig = new MockConfiguration(QStringLiteral("StateRunMatrixMock"));
    mockConfig->setHighLatency(skipForLinkType);
    mockConfig->setStartArmed(armed);

    QVERIFY(_startPX4MockLink(mockConfig));

    QVERIFY(_waitForActiveVehicle());

    QVERIFY(waitForInitialConnect());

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

    // Mission/GeoFence/Rally are skipped for high-latency/log-replay or when armed.
    // Check each plan type individually via per-mission-type request list counts.
    const int missionReqCount = _mockLink->receivedMissionRequestListCount(MAV_MISSION_TYPE_MISSION);
    const int fenceReqCount = _mockLink->receivedMissionRequestListCount(MAV_MISSION_TYPE_FENCE);
    const int rallyReqCount = _mockLink->receivedMissionRequestListCount(MAV_MISSION_TYPE_RALLY);
    if (!expectPlanRequestListTraffic) {
        QCOMPARE(missionReqCount, 0);
        QCOMPARE(fenceReqCount, 0);
        QCOMPARE(rallyReqCount, 0);
    } else {
        QVERIFY2(missionReqCount > 0, "Expected MISSION_REQUEST_LIST for missions");
        QVERIFY2(fenceReqCount > 0, "Expected MISSION_REQUEST_LIST for geofence");
        QVERIFY2(rallyReqCount > 0, "Expected MISSION_REQUEST_LIST for rally points");
    }

    _disconnectMockLink();
}

UT_REGISTER_TEST(InitialConnectTest)
