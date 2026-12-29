#include "SendMavCommandWithHandlerTest.h"

#include <QtCore/QRegularExpression>

#include "Fixtures/MavCommandFixtures.h"
#include "Fixtures/VehicleTime.h"
#include "MavCommandQueue.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"

bool SendMavCommandWithHandlerTest::_resultHandlerCalled = false;
bool SendMavCommandWithHandlerTest::_progressHandlerCalled = false;

void SendMavCommandWithHandlerTest::_mavCmdResultHandler(void* resultHandlerData, int compId, const mavlink_command_ack_t& ack, Vehicle::MavCmdResultFailureCode_t failureCode)
{
    const auto* testCase = static_cast<TestFixtures::MavCommandCase*>(resultHandlerData);
    _resultHandlerCalled = true;
    QCOMPARE(MAV_COMP_ID_AUTOPILOT1, compId);
    QCOMPARE(testCase->expectedCommandResult, ack.result);
    QCOMPARE(testCase->expectedFailureCode, failureCode);
}

void SendMavCommandWithHandlerTest::_mavCmdProgressHandler(void* progressHandlerData, int compId, const mavlink_command_ack_t& ack)
{
    const auto* testCase = static_cast<TestFixtures::MavCommandCase*>(progressHandlerData);
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _progressHandlerCalled = true;
    QCOMPARE(MAV_COMP_ID_AUTOPILOT1, compId);
    QCOMPARE(MAV_RESULT_IN_PROGRESS, ack.result);
    QCOMPARE(1, ack.progress);
    // Command should still be in list
    QVERIFY(vehicle->_findMavCommandListEntryIndex(MAV_COMP_ID_AUTOPILOT1, testCase->command) != -1);
}

void SendMavCommandWithHandlerTest::_performTestCases()
{
    // No-response test cases exhaust command retries, producing MavCommandQueue warnings.
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));
    Vehicle* const vehicle = _vehicle;
    QVERIFY(vehicle);
    auto& clock = TestFixtures::useManualClock(*vehicle->_mavCmdQueue);
    for (auto testCase : TestFixtures::kMavCommandCases) {
        qCDebug(UnitTestLog) << "Testing command" << testCase.command;
        Vehicle::MavCmdAckHandlerInfo_t handlerInfo = {};
        handlerInfo.resultHandler = _mavCmdResultHandler;
        handlerInfo.resultHandlerData = &testCase;
        handlerInfo.progressHandler = _mavCmdProgressHandler;
        handlerInfo.progressHandlerData = &testCase;
        _resultHandlerCalled = false;
        _progressHandlerCalled = false;
        _mockLink->clearReceivedMavCommandCounts();
        vehicle->sendMavCommandWithHandler(&handlerInfo, MAV_COMP_ID_AUTOPILOT1, testCase.command);
        if (testCase.expectInProgressResult) {
            QVERIFY_TRUE_WAIT(_progressHandlerCalled, TestTimeout::longMs());
        }
        QVERIFY(TestFixtures::expireAckWindows(clock, *_mockLink, testCase.command, testCase.ackTimeouts()));
        QVERIFY_TRUE_WAIT(_resultHandlerCalled, TestTimeout::longMs());
        QCOMPARE(_progressHandlerCalled, testCase.expectInProgressResult);
        QCOMPARE(_mockLink->receivedMavCommandCount(testCase.command), testCase.expectedSendCount);
        QCOMPARE(vehicle->_findMavCommandListEntryIndex(MAV_COMP_ID_AUTOPILOT1, testCase.command), -1);
    }
}

void SendMavCommandWithHandlerTest::_duplicateCommand()
{
    TestFixtures::MavCommandCase testCase = {MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE, MAV_RESULT_FAILED, false, Vehicle::MavCmdResultFailureDuplicateCommand, 1};
    Vehicle* const vehicle = _vehicle;
    QVERIFY(vehicle);
    Vehicle::MavCmdAckHandlerInfo_t handlerInfo = {};
    handlerInfo.resultHandler = _mavCmdResultHandler;
    handlerInfo.resultHandlerData = &testCase;
    handlerInfo.progressHandler = _mavCmdProgressHandler;
    handlerInfo.progressHandlerData = &testCase;
    _resultHandlerCalled = false;
    _progressHandlerCalled = false;
    _mockLink->clearReceivedMavCommandCounts();
    vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, testCase.command, true /* showError */);
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(testCase.command) == 1, TestTimeout::shortMs());
    QVERIFY(!_resultHandlerCalled);
    QVERIFY(!_progressHandlerCalled);
    vehicle->sendMavCommandWithHandler(&handlerInfo, MAV_COMP_ID_AUTOPILOT1, testCase.command);
    // Duplicate command response should happen immediately
    QVERIFY(_resultHandlerCalled);
    QVERIFY(vehicle->_findMavCommandListEntryIndex(MAV_COMP_ID_AUTOPILOT1, testCase.command) != -1);
    QCOMPARE(_mockLink->receivedMavCommandCount(testCase.command), 1);
}

void SendMavCommandWithHandlerTest::_compIdAllFailureMavCmdResultHandler(void* /*resultHandlerData*/, int compId, const mavlink_command_ack_t& ack,
                                                                         Vehicle::MavCmdResultFailureCode_t failureCode)
{
    _resultHandlerCalled = true;
    QCOMPARE(compId, MAV_COMP_ID_ALL);
    QCOMPARE(ack.result, MAV_RESULT_FAILED);
    QCOMPARE(failureCode, Vehicle::MavCmdResultCommandResultOnly);
}

void SendMavCommandWithHandlerTest::_compIdAllFailure()
{
    constexpr MAV_CMD command = MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE;
    Vehicle* const vehicle = _vehicle;
    QVERIFY(vehicle);
    Vehicle::MavCmdAckHandlerInfo_t handlerInfo = {};
    handlerInfo.resultHandler = _compIdAllFailureMavCmdResultHandler;
    _resultHandlerCalled = false;
    _mockLink->clearReceivedMavCommandCounts();
    vehicle->sendMavCommandWithHandler(&handlerInfo, MAV_COMP_ID_ALL, command);
    QCOMPARE(_resultHandlerCalled, true);
    QCOMPARE(vehicle->_findMavCommandListEntryIndex(MAV_COMP_ID_ALL, command), -1);
    QCOMPARE(_mockLink->receivedMavCommandCount(command), 0);
}

void SendMavCommandWithHandlerTest::_everyAttemptWaitsTheAckTimeout()
{
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));

    // A command which is resent and never answered
    TestFixtures::MavCommandCase testCase = {
        MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE, MAV_RESULT_FAILED, false, Vehicle::MavCmdResultFailureNoResponseToCommand, MavCommandQueue::kMaxRetryCount};
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    Vehicle::MavCmdAckHandlerInfo_t handlerInfo = {};
    handlerInfo.resultHandler = _mavCmdResultHandler;
    handlerInfo.resultHandlerData = &testCase;
    _resultHandlerCalled = false;
    _mockLink->clearReceivedMavCommandCounts();

    auto& clock = TestFixtures::useManualClock(*vehicle->_mavCmdQueue);
    vehicle->sendMavCommandWithHandler(&handlerInfo, MAV_COMP_ID_AUTOPILOT1, testCase.command);
    for (int attempt = 1; attempt <= MavCommandQueue::kMaxRetryCount; ++attempt) {
        QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(testCase.command) == attempt, TestTimeout::shortMs());
        QVERIFY(clock.advanceBy(MavCommandQueue::kAckTimeout));
        TestFixtures::deliverPendingMessages(*_mockLink);
        QCOMPARE(_mockLink->receivedMavCommandCount(testCase.command), attempt);
        QVERIFY(!_resultHandlerCalled);
        QVERIFY(clock.advanceToNext(MavCommandQueue::kResponseCheckInterval));
    }
    QVERIFY(_resultHandlerCalled);
    QCOMPARE(_mockLink->receivedMavCommandCount(testCase.command), testCase.expectedSendCount);
}

UT_REGISTER_TEST(SendMavCommandWithHandlerTest)
