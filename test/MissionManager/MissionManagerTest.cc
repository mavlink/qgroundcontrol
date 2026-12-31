#include "MissionManagerTest.h"

#include <cmath>
#include <iterator>
#include <limits>

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "Fixtures/VehicleTime.h"
#include "MAVLinkLib.h"
#include "MissionManager.h"
#include "MockLink.h"
#include "MultiSignalSpy.h"
#include "UnitTestCoords.h"
#include "Vehicle.h"

const MissionManagerTest::TestCase_t MissionManagerTest::_rgTestCases[] = {
    {"0\t0\t3\t16\t10\t20\t30\t40\t-10\t-20\t-30\t1\r\n",
     {0, QGeoCoordinate(-10.0, -20.0, -30.0), MAV_CMD_NAV_WAYPOINT, 10.0, 20.0, 30.0, 40.0, true, false, MAV_FRAME_GLOBAL_RELATIVE_ALT}},
    {"1\t0\t3\t17\t10\t20\t30\t40\t-10\t-20\t-30\t1\r\n",
     {1, QGeoCoordinate(-10.0, -20.0, -30.0), MAV_CMD_NAV_LOITER_UNLIM, 10.0, 20.0, 30.0, 40.0, true, false, MAV_FRAME_GLOBAL_RELATIVE_ALT}},
    {"2\t0\t3\t18\t10\t20\t30\t40\t-10\t-20\t-30\t1\r\n",
     {2, QGeoCoordinate(-10.0, -20.0, -30.0), MAV_CMD_NAV_LOITER_TURNS, 10.0, 20.0, 30.0, 40.0, true, false, MAV_FRAME_GLOBAL_RELATIVE_ALT}},
    {"3\t0\t3\t19\t10\t20\t30\t40\t-10\t-20\t-30\t1\r\n",
     {3, QGeoCoordinate(-10.0, -20.0, -30.0), MAV_CMD_NAV_LOITER_TIME, 10.0, 20.0, 30.0, 40.0, true, false, MAV_FRAME_GLOBAL_RELATIVE_ALT}},
    {"4\t0\t3\t21\t10\t20\t30\t40\t-10\t-20\t-30\t1\r\n",
     {4, QGeoCoordinate(-10.0, -20.0, -30.0), MAV_CMD_NAV_LAND, 10.0, 20.0, 30.0, 40.0, true, false, MAV_FRAME_GLOBAL_RELATIVE_ALT}},
    {"6\t0\t2\t112\t10\t20\t30\t40\t-10\t-20\t-30\t1\r\n",
     {5, QGeoCoordinate(-10.0, -20.0, -30.0), MAV_CMD_CONDITION_DELAY, 10.0, 20.0, 30.0, 40.0, true, false, MAV_FRAME_MISSION}},
};
const size_t MissionManagerTest::_cTestCases = sizeof(_rgTestCases) / sizeof(_rgTestCases[0]);

void MissionManagerTest::init()
{
    MissionControllerManagerTest::init();
    // All failure-handling tests deliberately trigger mission transfer failures which
    // cause showAppMessage() debug logs and a warning. Ignore them for the whole fixture.
    const QString appMessagePattern =
        QRegularExpression::escape(Vehicle::tr("Mission transfer failed. Error: %1")).replace(QRegularExpression::escape(QStringLiteral("%1")), QStringLiteral(".*"));
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression(appMessagePattern));
    ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("Mission transfer failed"));
    // ArduPilot metadata includes an invalid enum value for RTL_CONE_SLOPE; skip warning is expected.
    ignoreLogMessage("FirmwarePlugin.ParameterMetaData", QtWarningMsg, QRegularExpression("Skipping invalid enum value"));
}

void MissionManagerTest::_writeItems(MockLinkMissionItemHandler::FailureMode_t failureMode, MAV_MISSION_RESULT failureAckResult, bool shouldFail, int expectedErrorCode)
{
    _mockLink->setMissionItemFailureMode(failureMode, failureAckResult);
    // Setup our test case data
    QList<MissionItem*> missionItems;
    // Editor has a home position item on the front, so we do the same
    MissionItem* homeItem = new MissionItem(nullptr /* Vehicle */, this);
    homeItem->setCommand(MAV_CMD_NAV_WAYPOINT);
    homeItem->setParam5(47.3769);
    homeItem->setParam6(8.549444);
    homeItem->setParam7(0);
    homeItem->setSequenceNumber(0);
    missionItems.append(homeItem);
    for (size_t i = 0; i < _cTestCases; i++) {
        const TestCase_t* testCase = &_rgTestCases[i];
        MissionItem* missionItem = new MissionItem(this);
        QTextStream loadStream(testCase->itemStream, QIODevice::ReadOnly);
        QVERIFY(missionItem->load(loadStream));
        // Mission Manager expects to get 1-base sequence numbers for write
        missionItem->setSequenceNumber(missionItem->sequenceNumber() + 1);
        missionItems.append(missionItem);
    }
    auto& clock = TestFixtures::useManualClock(*_missionManager);
    _missionManager->writeMissionItems(missionItems);
    // writeMissionItems should emit these signals before returning:
    //      inProgressChanged
    QVERIFY(_missionManager->inProgress());
    QVERIFY(_multiSpyMissionManager->emittedOnce("inProgressChanged"));
    _checkInProgressValues(true);
    _multiSpyMissionManager->clearAllSignals();
    QVERIFY(TestFixtures::runTransfer(clock, *_mockLink, [this]() { return !_missionManager->inProgress(); }, PlanManager::kAckTimeout, PlanManager::_maxRetryCount + 1));
    QVERIFY(_multiSpyMissionManager->emittedOnce("inProgressChanged", "sendComplete"));
    QVERIFY_NO_FAILURE(_checkInProgressValues(false));
    QCOMPARE(_multiSpyMissionManager->argument<bool>("sendComplete"), shouldFail);
    if (shouldFail) {
        QVERIFY(_multiSpyMissionManager->emittedOnce("error"));
        // Validate error signal values
        QSignalSpy* spy = _multiSpyMissionManager->spy("error");
        QList<QVariant> signalArgs = spy->takeFirst();
        QCOMPARE(signalArgs.count(), 2);
        if (expectedErrorCode >= 0) {
            QCOMPARE(signalArgs[0].toInt(), expectedErrorCode);
        }
        qCDebug(UnitTestLog) << signalArgs[1].toString();
    } else {
        QVERIFY(_multiSpyMissionManager->notEmitted("error"));
        // Validate item count in mission manager
        int expectedCount = (int) _cTestCases;
        if (_mockLink->getFirmwareType() == MAV_AUTOPILOT_ARDUPILOTMEGA) {
            // Home position at position 0 comes from vehicle
            expectedCount++;
        }
        QCOMPARE(_missionManager->missionItems().count(), expectedCount);
    }
    _multiSpyMissionManager->clearAllSignals();
}

void MissionManagerTest::_roundTripItems(MockLinkMissionItemHandler::FailureMode_t failureMode, MAV_MISSION_RESULT failureAckResult, bool shouldFail)
{
    QVERIFY_NO_FAILURE(_writeItems(MockLinkMissionItemHandler::FailNone, failureAckResult, false));
    _mockLink->setMissionItemFailureMode(failureMode, failureAckResult);
    auto& clock = TestFixtures::useManualClock(*_missionManager);
    _missionManager->loadFromVehicle();
    // requestMissionItems should emit inProgressChanged signal before returning so no need to wait for it
    QVERIFY(_missionManager->inProgress());
    QVERIFY(_multiSpyMissionManager->onlyEmittedOnce("inProgressChanged"));
    _checkInProgressValues(true);
    _multiSpyMissionManager->clearAllSignals();
    QVERIFY(TestFixtures::runTransfer(clock, *_mockLink, [this]() { return !_missionManager->inProgress(); }, PlanManager::kAckTimeout, PlanManager::_maxRetryCount + 1));
    QVERIFY(_multiSpyMissionManager->emittedOnce("inProgressChanged", "newMissionItemsAvailable"));
    QVERIFY_NO_FAILURE(_checkInProgressValues(false));
    if (shouldFail) {
        QVERIFY(_multiSpyMissionManager->emittedOnce("error"));
        // Validate error signal values
        QSignalSpy* spy = _multiSpyMissionManager->spy("error");
        QList<QVariant> signalArgs = spy->takeFirst();
        QCOMPARE(signalArgs.count(), 2);
        qCDebug(UnitTestLog) << signalArgs[1].toString();
    } else {
        QVERIFY(_multiSpyMissionManager->notEmitted("error"));
    }
    _multiSpyMissionManager->clearAllSignals();
    // Validate returned items
    int cMissionItemsExpected;
    if (shouldFail) {
        cMissionItemsExpected = 0;
    } else {
        cMissionItemsExpected = (int) _cTestCases;
        if (_mockLink->getFirmwareType() == MAV_AUTOPILOT_ARDUPILOTMEGA) {
            // Home position at position 0 comes from vehicle
            cMissionItemsExpected++;
        }
    }
    QCOMPARE(_missionManager->missionItems().count(), (int) cMissionItemsExpected);
    int firstActualItem = 0;
    if (_mockLink->getFirmwareType() == MAV_AUTOPILOT_ARDUPILOTMEGA) {
        // First item is home position, don't validate it
        firstActualItem++;
    }
    int testCaseIndex = 0;
    for (int actualItemIndex = firstActualItem; actualItemIndex < cMissionItemsExpected; actualItemIndex++) {
        const TestCase_t* testCase = &_rgTestCases[testCaseIndex];
        int expectedSequenceNumber = testCase->expectedItem.sequenceNumber;
        if (_mockLink->getFirmwareType() == MAV_AUTOPILOT_ARDUPILOTMEGA) {
            // Account for home position in first item
            expectedSequenceNumber++;
        }
        MissionItem* actual = _missionManager->missionItems()[actualItemIndex];
        qCDebug(UnitTestLog) << "Test case" << testCaseIndex;
        QCOMPARE(actual->sequenceNumber(), expectedSequenceNumber);
        QCOMPARE(actual->coordinate().latitude(), testCase->expectedItem.coordinate.latitude());
        QCOMPARE(actual->coordinate().longitude(), testCase->expectedItem.coordinate.longitude());
        QCOMPARE(actual->coordinate().altitude(), testCase->expectedItem.coordinate.altitude());
        QCOMPARE((int) actual->command(), (int) testCase->expectedItem.command);
        QCOMPARE(actual->param1(), testCase->expectedItem.param1);
        QCOMPARE(actual->param2(), testCase->expectedItem.param2);
        QCOMPARE(actual->param3(), testCase->expectedItem.param3);
        QCOMPARE(actual->param4(), testCase->expectedItem.param4);
        QCOMPARE(actual->autoContinue(), testCase->expectedItem.autocontinue);
        QCOMPARE(actual->frame(), testCase->expectedItem.frame);
        testCaseIndex++;
    }
}

void MissionManagerTest::_currentMissionItem_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("firmware");
    QTest::addColumn<int>("firstWaypoint");

    QTest::newRow("px4") << MAV_AUTOPILOT_PX4 << 0;
    if (apmFirmwareSupported()) {
        QTest::newRow("ardupilot") << MAV_AUTOPILOT_ARDUPILOTMEGA << 1;
    }
}

void MissionManagerTest::_currentMissionItem()
{
    QFETCH(MAV_AUTOPILOT, firmware);
    QFETCH(int, firstWaypoint);

    QVERIFY_NO_FAILURE(_initForFirmwareType(firmware));
    QVERIFY_NO_FAILURE(_writeItems(MockLinkMissionItemHandler::FailNone, MAV_MISSION_ACCEPTED, false));
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->coordinate().isValid(), TestTimeout::mediumMs());

    const auto reportCurrent = [this](int index) {
        mavlink_mission_current_t current{};
        current.seq = static_cast<uint16_t>(index);
        mavlink_message_t message{};
        (void) mavlink_msg_mission_current_encode(_vehicle->id(), MAV_COMP_ID_AUTOPILOT1, &message, &current);
        _mockLink->respondWithMavlinkMessage(message);
    };

    // ArduPilot includes home in its mission. Both vehicles display the first waypoint as item one.
    reportCurrent(firstWaypoint);
    QTRY_COMPARE_WITH_TIMEOUT(_vehicle->missionItemIndex()->rawValue().toInt(), 1, TestTimeout::mediumMs());
    const auto target = _missionManager->missionItems().at(firstWaypoint)->coordinate();
    QCOMPARE_FUZZY(_vehicle->headingToNextWP()->rawValue().toDouble(), _vehicle->coordinate().azimuthTo(target), 0.01);

    reportCurrent(_missionManager->missionItems().size());
    QTRY_VERIFY_WITH_TIMEOUT(qIsNaN(_vehicle->headingToNextWP()->rawValue().toDouble()), TestTimeout::mediumMs());
}

void MissionManagerTest::_testWriteFailureHandlingWorker()
{
    struct WriteTestCase_t
    {
        const char* failureText;
        MockLinkMissionItemHandler::FailureMode_t failureMode;
        bool shouldFail;
        int expectedErrorCode = -1;
        bool px4Only = false;
    };

    static const WriteTestCase_t rgTestCases[] = {
        {"No Failure", MockLinkMissionItemHandler::FailNone, false},
        {"FailWriteMissionCountNoResponse", MockLinkMissionItemHandler::FailWriteMissionCountNoResponse, true},
        {"FailWriteMissionCountFirstResponse", MockLinkMissionItemHandler::FailWriteMissionCountFirstResponse, false},
        {"FailWriteRequest1NoResponse", MockLinkMissionItemHandler::FailWriteRequest1NoResponse, true},
        {"FailWriteRequest0IncorrectSequence", MockLinkMissionItemHandler::FailWriteRequest0IncorrectSequence, true},
        {"FailWriteRequest1IncorrectSequence", MockLinkMissionItemHandler::FailWriteRequest1IncorrectSequence, true},
        {"FailWriteRequest0ErrorAck", MockLinkMissionItemHandler::FailWriteRequest0ErrorAck, true},
        {"FailWriteRequest1ErrorAck", MockLinkMissionItemHandler::FailWriteRequest1ErrorAck, true},
        {"FailWriteFinalAckNoResponse", MockLinkMissionItemHandler::FailWriteFinalAckNoResponse, true, PlanManager::MaxRetryExceeded},
        {"FailWriteFinalAckFirstResponse", MockLinkMissionItemHandler::FailWriteFinalAckFirstResponse, false, -1, true},
        {"FailWriteFinalAckErrorOnResend", MockLinkMissionItemHandler::FailWriteFinalAckErrorOnResend, true, PlanManager::ProtocolError},
        {"FailWriteFinalAckErrorAck", MockLinkMissionItemHandler::FailWriteFinalAckErrorAck, true},
        {"FailWriteFinalAckMissingRequests", MockLinkMissionItemHandler::FailWriteFinalAckMissingRequests, true},
    };
    for (size_t i = 0; i < std::size(rgTestCases); i++) {
        const WriteTestCase_t* pCase = &rgTestCases[i];
        if (pCase->px4Only && _mockLink->getFirmwareType() != MAV_AUTOPILOT_PX4) {
            // ArduPilot rejects the resent last item instead of re-acking it, see FailWriteFinalAckErrorOnResend
            continue;
        }
        qCDebug(UnitTestLog) << "TEST CASE _testWriteFailureHandlingWorker" << pCase->failureText;
        QVERIFY_NO_FAILURE(_writeItems(pCase->failureMode, MAV_MISSION_ERROR, pCase->shouldFail, pCase->expectedErrorCode));
        _mockLink->resetMissionItemHandler();
    }
}

void MissionManagerTest::_testReadFailureHandlingWorker()
{
    struct ReadTestCase_t
    {
        const char* failureText;
        MockLinkMissionItemHandler::FailureMode_t failureMode;
        bool shouldFail;
    };

    static const ReadTestCase_t rgTestCases[] = {
        {"No Failure", MockLinkMissionItemHandler::FailNone, false},
        {"FailReadRequestListNoResponse", MockLinkMissionItemHandler::FailReadRequestListNoResponse, true},
        {"FailReadRequestListFirstResponse", MockLinkMissionItemHandler::FailReadRequestListFirstResponse, false},
        {"FailReadRequest0NoResponse", MockLinkMissionItemHandler::FailReadRequest0NoResponse, true},
        {"FailReadRequest1NoResponse", MockLinkMissionItemHandler::FailReadRequest1NoResponse, true},
        {"FailReadRequest1FirstResponse", MockLinkMissionItemHandler::FailReadRequest1FirstResponse, false},
        {"FailReadRequest0IncorrectSequence", MockLinkMissionItemHandler::FailReadRequest0IncorrectSequence, true},
        {"FailReadRequest1IncorrectSequence", MockLinkMissionItemHandler::FailReadRequest1IncorrectSequence, true},
        {"FailReadRequest0ErrorAck", MockLinkMissionItemHandler::FailReadRequest0ErrorAck, true},
        {"FailReadRequest1ErrorAck", MockLinkMissionItemHandler::FailReadRequest1ErrorAck, true},
    };
    for (size_t i = 0; i < std::size(rgTestCases); i++) {
        const ReadTestCase_t* pCase = &rgTestCases[i];
        qCDebug(UnitTestLog) << "TEST CASE _testReadFailureHandlingWorker" << pCase->failureText;
        QVERIFY_NO_FAILURE(_roundTripItems(pCase->failureMode, MAV_MISSION_ERROR, pCase->shouldFail));
        _mockLink->resetMissionItemHandler();
        _multiSpyMissionManager->clearAllSignals();
    }
}

void MissionManagerTest::_testWriteFailureHandlingAPM()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);
    _testWriteFailureHandlingWorker();
}

void MissionManagerTest::_testReadFailureHandlingAPM()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);
    _testReadFailureHandlingWorker();
}

void MissionManagerTest::_testWriteFailureHandlingPX4()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    _testWriteFailureHandlingWorker();
}

void MissionManagerTest::_testReadFailureHandlingPX4()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    _testReadFailureHandlingWorker();
}

void MissionManagerTest::_testErrorAckFailureStrings()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    struct ErrorStringTestCase_t
    {
        const char* ackResultStr;
        MAV_MISSION_RESULT ackResult;
    };

    static const ErrorStringTestCase_t rgTestCases[] = {
        {"MAV_MISSION_UNSUPPORTED_FRAME", MAV_MISSION_UNSUPPORTED_FRAME}, {"MAV_MISSION_UNSUPPORTED", MAV_MISSION_UNSUPPORTED},
        {"MAV_MISSION_INVALID_PARAM1", MAV_MISSION_INVALID_PARAM1},       {"MAV_MISSION_INVALID_PARAM2", MAV_MISSION_INVALID_PARAM2},
        {"MAV_MISSION_INVALID_PARAM3", MAV_MISSION_INVALID_PARAM3},       {"MAV_MISSION_INVALID_PARAM4", MAV_MISSION_INVALID_PARAM4},
        {"MAV_MISSION_INVALID_PARAM5_X", MAV_MISSION_INVALID_PARAM5_X},   {"MAV_MISSION_INVALID_PARAM6_Y", MAV_MISSION_INVALID_PARAM6_Y},
        {"MAV_MISSION_INVALID_PARAM7", MAV_MISSION_INVALID_PARAM7},       {"MAV_MISSION_INVALID_SEQUENCE", MAV_MISSION_INVALID_SEQUENCE},
    };
    for (size_t i = 0; i < std::size(rgTestCases); i++) {
        const ErrorStringTestCase_t* pCase = &rgTestCases[i];
        qCDebug(UnitTestLog) << "TEST CASE _testErrorAckFailureStrings" << pCase->ackResultStr;
        _writeItems(MockLinkMissionItemHandler::FailWriteRequest1ErrorAck, pCase->ackResult, true /* shouldFail */);
        _mockLink->resetMissionItemHandler();
    }
}

void MissionManagerTest::_testArduPilotGuidedGoto()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    QVERIFY_NO_FAILURE(_initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA));
    // MockLink uses the last transfer's mission type when acknowledging the guided item.
    QVERIFY_NO_FAILURE(_writeItems(MockLinkMissionItemHandler::FailNone, MAV_MISSION_ERROR, false));

    constexpr float relativeAltitude = 17.0f;
    _vehicle->sendMavCommand(_vehicle->defaultComponentId(), MAV_CMD_NAV_TAKEOFF, false, 0, 0, 0, 0, 0, 0, relativeAltitude);
    QTRY_COMPARE_WITH_TIMEOUT(_vehicle->altitudeRelative()->rawValue().toFloat(), relativeAltitude, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->coordinate().isValid(), TestTimeout::mediumMs());
    QGeoCoordinate target = _vehicle->coordinate().atDistanceAndAzimuth(30, 90);
    target.setAltitude(123);

    // The first request also sends a guided waypoint while support for DO_REPOSITION is unknown.
    QVERIFY(_vehicle->guidedModeGotoLocation(target));
    QVERIFY(_vehicle->guidedMode());
    QVERIFY(_missionManager->inProgress());
    mavlink_message_t message{};
    QTRY_VERIFY_WITH_TIMEOUT(_mockLink->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_MISSION_ITEM, message), TestTimeout::mediumMs());
    mavlink_mission_item_t item{};
    mavlink_msg_mission_item_decode(&message, &item);
    QCOMPARE(item.command, static_cast<uint16_t>(MAV_CMD_NAV_WAYPOINT));
    QCOMPARE(item.current, 2);
    QCOMPARE(item.frame, static_cast<uint8_t>(MAV_FRAME_GLOBAL_RELATIVE_ALT));
    QCOMPARE(item.x, static_cast<float>(target.latitude()));
    QCOMPARE(item.y, static_cast<float>(target.longitude()));
    QCOMPARE(item.z, relativeAltitude);
    _mockLink->sendUnexpectedMissionAck(MAV_MISSION_ACCEPTED);
    QTRY_VERIFY_WITH_TIMEOUT(!_missionManager->inProgress(), TestTimeout::mediumMs());

    // The command ACK confirms support, so subsequent requests skip the guided item.
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_DO_REPOSITION), 1);
    QTRY_VERIFY_WITH_TIMEOUT(!_vehicle->isMavCommandPending(_vehicle->defaultComponentId(), MAV_CMD_DO_REPOSITION), TestTimeout::mediumMs());
    QVERIFY(_vehicle->guidedModeGotoLocation(target));
    QTRY_COMPARE_WITH_TIMEOUT(_mockLink->receivedMavCommandCount(MAV_CMD_DO_REPOSITION), 2, TestTimeout::mediumMs());
    QCOMPARE(_mockLink->receivedMavlinkMessageCount(MAVLINK_MSG_ID_MISSION_ITEM), 1);
    QVERIFY(!_missionManager->inProgress());
}

void MissionManagerTest::_testGuidedItemRejected()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    // MockLink acks with the plan type of the last transfer, so make that a mission
    _writeItems(MockLinkMissionItemHandler::FailNone, MAV_MISSION_ERROR, false /* shouldFail */);

    // MockLink does not answer the guided MISSION_ITEM itself
    _missionManager->writeArduPilotGuidedMissionItem(QGeoCoordinate(47.3769, 8.549444, 10), false /* altChangeOnly */);
    QVERIFY(_missionManager->inProgress());
    _mockLink->sendUnexpectedMissionAck(MAV_MISSION_DENIED);

    QVERIFY_WAIT_SIGNAL((*_multiSpyMissionManager), "error", _missionManagerSignalWaitTime);
    const QList<QVariant> signalArgs = _multiSpyMissionManager->spy("error")->takeFirst();
    QCOMPARE(signalArgs[0].toInt(), static_cast<int>(PlanManager::VehicleAckError));
    QCOMPARE(signalArgs[1].toString(), PlanManager::tr("Vehicle did not accept guided item. Error: %1").arg(PlanManager::tr("Not accepting any mission commands.")));
    QVERIFY(!_missionManager->inProgress());
}

void MissionManagerTest::_testDoSetActuatorParam5And6()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const double nan = std::numeric_limits<double>::quiet_NaN();
    QList<MissionItem*> missionItems;
    // Home position item, not sent to PX4
    missionItems.append(new MissionItem(0, MAV_CMD_NAV_WAYPOINT, MAV_FRAME_GLOBAL, 0, 0, 0, 0, 47.3769, 8.549444, 0, true, false, this));
    missionItems.append(new MissionItem(1, MAV_CMD_DO_SET_ACTUATOR, MAV_FRAME_MISSION, nan, nan, nan, nan, 0.5, nan, 0, true, false, this));
    _missionManager->writeMissionItems(missionItems);
    QVERIFY_WAIT_SIGNAL((*_multiSpyMissionManager), "sendComplete", _missionManagerSignalWaitTime);
    _multiSpyMissionManager->clearAllSignals();

    // MISSION_ITEM_INT carries actuators 5/6 scaled by 1e7, INT32_MAX to leave unchanged
    const mavlink_mission_item_int_t sent = _mockLink->missionItem(0);
    QCOMPARE(sent.command, static_cast<uint16_t>(MAV_CMD_DO_SET_ACTUATOR));
    QCOMPARE(sent.x, 5000000);
    QCOMPARE(sent.y, std::numeric_limits<int32_t>::max());

    _missionManager->loadFromVehicle();
    QVERIFY_WAIT_SIGNAL((*_multiSpyMissionManager), "newMissionItemsAvailable", _missionManagerSignalWaitTime);
    QCOMPARE(_missionManager->missionItems().count(), 1);
    const MissionItem* received = _missionManager->missionItems()[0];
    QCOMPARE(received->param5(), 0.5);
    QVERIFY(std::isnan(received->param6()));
}

#include "UnitTest.h"

UT_REGISTER_TEST(MissionManagerTest)
