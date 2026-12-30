#include "RetryableRequestMessageStateTest.h"

#include <chrono>
#include <memory>

#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "Fixtures/RAIIFixtures.h"
#include "Fixtures/VehicleTime.h"
#include "MAVLinkLib.h"
#include "ManualScheduler.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "RequestMessageCoordinator.h"
#include "RetryableRequestMessageState.h"
#include "StateTestCommon.h"
#include "VehicleStateMachine.h"

using namespace std::chrono_literals;

namespace {

constexpr auto kAttemptTimeout = 500ms;

}  // namespace

void RetryableRequestMessageStateTest::_testSuccessFirstAttempt()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());

    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle != nullptr);

    VehicleStateMachine machine(QStringLiteral("TestMachine"), vehicle);
    bool messageReceived = false;

    _mockLink->setRequestMessageFailureMode(MockLink::FailRequestMessageNone);

    auto* requestState = new RetryableRequestMessageState(
        QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG,
        [&messageReceived](Vehicle*, const mavlink_message_t& msg) {
            QCOMPARE(msg.msgid, static_cast<uint32_t>(MAVLINK_MSG_ID_DEBUG));
            messageReceived = true;
        },
        2  // max retries
    );
    finishOn(machine, requestState, &QGCState::advance);

    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);
    machine.start();

    QVERIFY(finishedSpy.wait(TestTimeout::mediumMs()));
    QVERIFY(messageReceived);
    QCOMPARE(requestState->retryCount(), 0);  // No retries needed
    QCOMPARE(requestState->lastFailureCode(), Vehicle::RequestMessageNoFailure);
}

void RetryableRequestMessageStateTest::_testRetryOnFailure()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    auto& clock = useManualClock(ClockTarget::Commands);
    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle, nullptr, &clock);
    _mockLink->clearReceivedMavCommandCounts();
    _mockLink->setRequestMessageFailureMode(MockLink::FailRequestMessageCommandAcceptedMsgNotSent);

    constexpr int maxRetries = 2;
    bool messageReceived = false;
    auto* requestState = new RetryableRequestMessageState(
        QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG, [&messageReceived](Vehicle*, const mavlink_message_t&) { messageReceived = true; }, maxRetries);
    finishOn(machine, requestState, &QGCState::advance);
    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);
    expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
    machine.start();

    for (int attempt = 1; attempt <= maxRetries + 1; ++attempt) {
        QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == attempt, TestTimeout::shortMs());
        QCOMPARE(requestState->retryCount(), attempt - 1);
        QVERIFY(TestFixtures::expireMessageWait(clock, *_vehicle));
    }
    QVERIFY_SIGNAL_COUNT_WAIT(finishedSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(!messageReceived);
    QCOMPARE(requestState->lastFailureCode(), Vehicle::RequestMessageFailureMessageNotReceived);
}

bool RetryableRequestMessageStateTest::_waitForNoAutopilotRequests()
{
    Vehicle* const vehicle = MultiVehicleManager::instance()->activeVehicle();
    return vehicle &&
        UnitTest::waitForCondition(
               [vehicle]() {
                   return !vehicle->_reqMsgCoord->hasPendingRequests(MAV_COMP_ID_AUTOPILOT1) && !vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE);
               },
               TestTimeout::longMs(), QStringLiteral("no requests to the autopilot outstanding"));
}

void RetryableRequestMessageStateTest::_sendWithheldDebugReply()
{
    _mockLink->sendUnexpectedCommandAck(MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED);
    mavlink_message_t debugMessage{};
    (void) mavlink_msg_debug_pack_chan(static_cast<uint8_t>(_mockLink->vehicleId()), MAV_COMP_ID_AUTOPILOT1, _mockLink->outgoingMavlinkChannel(), &debugMessage, 0, 0, 0);
    _mockLink->respondWithMavlinkMessage(debugMessage);
}

void RetryableRequestMessageStateTest::_testRetryAfterTimeout_data()
{
    QTest::addColumn<bool>("timedOutRequestAnswered");
    QTest::addColumn<bool>("afterSecondTimeoutInterval");

    QTest::newRow("timed out request fails") << false << false;
    QTest::newRow("timed out request answered late") << true << false;
    QTest::newRow("timed out request fails after a second timeout interval") << false << true;
}

void RetryableRequestMessageStateTest::_testRetryAfterTimeout()
{
    QFETCH(bool, timedOutRequestAnswered);
    QFETCH(bool, afterSecondTimeoutInterval);

    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    // The vehicle does not answer and the command queue does not give up while the test runs, so only the
    // state's own timeout ends the first attempt.
    TestFixtures::MavCommandAckTimeoutFixture ackTimeout(TestTimeout::longMs());
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();

    ManualScheduler scheduler;
    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle, nullptr, &scheduler);
    int handlerCallCount = 0;
    // One retry, as the initial connect sequence uses
    const int maxRetries = 1;
    auto* requestState = new RetryableRequestMessageState(
        QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG, [&handlerCallCount](Vehicle*, const mavlink_message_t&) { handlerCallCount++; }, maxRetries,
        MAV_COMP_ID_AUTOPILOT1, kAttemptTimeout.count());
    finishOn(machine, requestState, &QGCState::advance);

    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);
    expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, QRegularExpression("^Timeout \"TestMachine:RequestDebug\""));
    machine.start();

    QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == 1, TestTimeout::shortMs());
    QVERIFY(scheduler.advanceBy(kAttemptTimeout - 1ms));
    QCOMPARE(requestState->retryCount(), 0);
    QVERIFY(scheduler.advanceBy(1ms));
    QCOMPARE(requestState->retryCount(), 1);
    verifyExpectedLogMessage();
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG), 1);

    if (afterSecondTimeoutInterval) {
        // Vehicle still tracks the first request, so the retry cannot be sent yet and must not be given up
        QVERIFY(scheduler.advanceBy(kAttemptTimeout));
        QCOMPARE(scheduler.pendingCount(), 0);
        QCOMPARE(finishedSpy.count(), 0);
        QCOMPARE(requestState->retryCount(), 1);
        QCOMPARE(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG), 1);
    }

    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG, false);
    if (timedOutRequestAnswered) {
        _sendWithheldDebugReply();
    } else {
        _mockLink->sendUnexpectedCommandAck(MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_FAILED);
    }

    QVERIFY_SIGNAL_COUNT_WAIT(finishedSpy, 1, TestTimeout::mediumMs());
    QCOMPARE(handlerCallCount, 1);
    QCOMPARE(requestState->lastFailureCode(), Vehicle::RequestMessageNoFailure);
    QCOMPARE(requestState->retryCount(), 1);
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG), timedOutRequestAnswered ? 1 : 2);
}

void RetryableRequestMessageStateTest::_testRefusedRequestEndsAtItsTimeout()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    // Another request for the message is outstanding until the test sends the reply, so the vehicle refuses the
    // request of the state
    TestFixtures::MavCommandAckTimeoutFixture ackTimeout(TestTimeout::longMs());
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();
    int otherRequestResults = 0;
    _vehicle->requestMessage(
        [](void* resultHandlerData, MAV_RESULT, Vehicle::RequestMessageResultHandlerFailureCode_t, const mavlink_message_t&) { ++*static_cast<int*>(resultHandlerData); },
        &otherRequestResults, MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG);
    QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == 1, TestTimeout::shortMs());

    ManualScheduler scheduler;
    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle, nullptr, &scheduler);
    int handlerCallCount = 0;
    const int maxRetries = 1;
    auto* requestState = new RetryableRequestMessageState(
        QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG, [&handlerCallCount](Vehicle*, const mavlink_message_t&) { handlerCallCount++; }, maxRetries,
        MAV_COMP_ID_AUTOPILOT1, kAttemptTimeout.count());
    finishOn(machine, requestState, &QGCState::advance);

    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);
    expectLogMessage("Vehicle.RequestMessageCoordinator", QtWarningMsg, QRegularExpression("failing exact duplicate"));
    QVERIFY(startAndWaitForEntered(&machine, requestState));
    verifyExpectedLogMessage();
    QCOMPARE(requestState->lastFailureCode(), Vehicle::RequestMessageFailureDuplicate);

    // The other request is answered while the refused attempt waits for its timeout
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG, false);
    _sendWithheldDebugReply();
    QVERIFY_TRUE_WAIT(otherRequestResults == 1, TestTimeout::shortMs());
    QCOMPARE(requestState->retryCount(), 0);
    QCOMPARE(finishedSpy.count(), 0);

    // The retry is sent at the timeout, when the vehicle takes it
    expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, QRegularExpression("^Timeout \"TestMachine:RequestDebug\""));
    QVERIFY(scheduler.advanceBy(kAttemptTimeout));
    QVERIFY_SIGNAL_COUNT_WAIT(finishedSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(handlerCallCount, 1);
    QCOMPARE(requestState->retryCount(), 1);
    QCOMPARE(requestState->lastFailureCode(), Vehicle::RequestMessageNoFailure);
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG), 2);
    QCOMPARE(otherRequestResults, 1);
}

void RetryableRequestMessageStateTest::_testMaxRetriesExhausted()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    auto& clock = useManualClock(ClockTarget::Commands);
    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle, nullptr, &clock);
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();

    auto* requestState =
        new RetryableRequestMessageState(QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG, nullptr, 1, MAV_COMP_ID_AUTOPILOT1, kAttemptTimeout.count());
    finishOn(machine, requestState, &QGCState::advance);
    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);
    QSignalSpy exhaustedSpy(requestState, &RetryableRequestMessageState::retriesExhausted);
    ignoreLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, QRegularExpression("^Timeout \"TestMachine:RequestDebug\""));
    expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));
    expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
    machine.start();

    // The state times out first. Its retry must wait until the command queue gives up the original request.
    QVERIFY(TestFixtures::expireAckWindows(clock, *_mockLink, MAV_CMD_REQUEST_MESSAGE, MavCommandQueue::kMaxRetryCount));
    verifyExpectedLogMessage();
    QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == MavCommandQueue::kMaxRetryCount + 1, TestTimeout::shortMs());
    QCOMPARE(requestState->retryCount(), 1);
    QCOMPARE(exhaustedSpy.count(), 0);
    QVERIFY(clock.advanceBy(kAttemptTimeout));
    QVERIFY_SIGNAL_COUNT_WAIT(finishedSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(exhaustedSpy.count(), 1);
}

void RetryableRequestMessageStateTest::_testFailOnMaxRetries()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    // The vehicle does not answer and the command queue does not give up while the test runs, so the failure
    // can only come from the state's own timeout.
    TestFixtures::MavCommandAckTimeoutFixture ackTimeout(TestTimeout::longMs());
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();

    ManualScheduler scheduler;
    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle, nullptr, &scheduler);
    int failureHandlerCallCount = 0;

    auto* requestState = new RetryableRequestMessageState(
        QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG, nullptr,
        0,                                    // No retries
        MAV_COMP_ID_AUTOPILOT1, kAttemptTimeout.count());
    requestState->setFailOnMaxRetries(true);  // Emit error() instead of advance()
    requestState->setFailureHandler([&failureHandlerCallCount](auto, auto) { failureHandlerCallCount++; });
    // Without transitions the state stays active after it has reported the failure
    machine.setInitialState(requestState);

    QSignalSpy errorSpy(requestState, &QGCState::error);
    QSignalSpy advanceSpy(requestState, &QGCState::advance);
    QSignalSpy retriesExhaustedSpy(requestState, &RetryableRequestMessageState::retriesExhausted);
    QSignalSpy messageReceivedSpy(requestState, &RetryableRequestMessageState::messageReceived);
    expectLogMessage("Utilities.StateMachine.QGCStateMachine", QtWarningMsg, QRegularExpression("^Timeout \"TestMachine:RequestDebug\""));
    expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
    machine.start();

    QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == 1, TestTimeout::shortMs());
    QVERIFY(scheduler.advanceBy(kAttemptTimeout));
    QCOMPARE(errorSpy.count(), 1);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(advanceSpy.count(), 0);

    // A reply to the request the state has given up on changes nothing
    _sendWithheldDebugReply();
    QVERIFY(_waitForNoAutopilotRequests());
    QCOMPARE(messageReceivedSpy.count(), 0);
    QCOMPARE(failureHandlerCallCount, 1);
    QCOMPARE(retriesExhaustedSpy.count(), 1);
    QCOMPARE(errorSpy.count(), 1);
}

void RetryableRequestMessageStateTest::_testFailOnMaxRetriesWhenVehicleReportsFailure()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    // The vehicle accepts the command and does not send the message, which Vehicle reports well before the
    // state's own timeout
    _mockLink->setRequestMessageFailureMode(MockLink::FailRequestMessageCommandAcceptedMsgNotSent);

    auto& clock = useManualClock(ClockTarget::Commands);
    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle, nullptr, &clock);
    auto* requestState = new RetryableRequestMessageState(QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG, nullptr, 0 /* maxRetries */);
    requestState->setFailOnMaxRetries(true);
    finishOn(machine, requestState, &QGCState::error);

    QSignalSpy errorSpy(requestState, &QGCState::error);
    QSignalSpy advanceSpy(requestState, &QGCState::advance);
    QSignalSpy timedOutSpy(requestState, &WaitStateBase::timedOut);
    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);
    expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
    QVERIFY(startAndWaitForEntered(&machine, requestState));
    QVERIFY(TestFixtures::expireMessageWait(clock, *_vehicle));

    QVERIFY_SIGNAL_COUNT_WAIT(finishedSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(requestState->lastFailureCode(), Vehicle::RequestMessageFailureMessageNotReceived);
    QCOMPARE(timedOutSpy.count(), 0);
    QCOMPARE(errorSpy.count(), 1);
    QCOMPARE(advanceSpy.count(), 0);
}

void RetryableRequestMessageStateTest::_testStateDestroyedWhileRequestOutstanding()
{
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);
    QVERIFY(_waitForNoAutopilotRequests());

    // The request stays outstanding until the test sends the reply
    TestFixtures::MavCommandAckTimeoutFixture ackTimeout(TestTimeout::longMs());
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();

    auto machine = std::make_unique<VehicleStateMachine>(QStringLiteral("TestMachine"), _vehicle);
    int handlerCallCount = 0;
    auto* requestState = new RetryableRequestMessageState(
        QStringLiteral("RequestDebug"), machine.get(), MAVLINK_MSG_ID_DEBUG, [&handlerCallCount](Vehicle*, const mavlink_message_t&) { handlerCallCount++; });
    finishOn(*machine, requestState, &QGCState::advance);
    machine->start();
    QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == 1, TestTimeout::shortMs());

    // The vehicle holds a pointer to the state for the reply, which must not be used once the state is gone
    machine.reset();
    _sendWithheldDebugReply();
    QVERIFY(_waitForNoAutopilotRequests());
    QCOMPARE(handlerCallCount, 0);
}

void RetryableRequestMessageStateTest::_testVehicleDestroyedWhileMachineAlive_data()
{
    QTest::addColumn<bool>("requestOutstanding");

    QTest::newRow("before the machine starts") << false;
    QTest::newRow("while the request is outstanding") << true;
}

void RetryableRequestMessageStateTest::_testVehicleDestroyedWhileMachineAlive()
{
    QFETCH(bool, requestOutstanding);

    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(_vehicle);

    VehicleStateMachine machine(QStringLiteral("TestMachine"), _vehicle);
    auto* requestState = new RetryableRequestMessageState(QStringLiteral("RequestDebug"), &machine, MAVLINK_MSG_ID_DEBUG);
    finishOn(machine, requestState, &QGCState::error);
    QCOMPARE(machine.vehicle(), _vehicle);
    QSignalSpy finishedSpy(&machine, &QStateMachine::finished);

    // Only the loss of the vehicle ends the request
    TestFixtures::MavCommandAckTimeoutFixture ackTimeout(TestTimeout::longMs());
    if (requestOutstanding) {
        QVERIFY(_waitForNoAutopilotRequests());
        _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_DEBUG);
        _mockLink->clearReceivedMavCommandCounts();
        machine.start();
        QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG) == 1, TestTimeout::shortMs());
        expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Vehicle destroyed while requesting message"));
    }

    const QPointer<Vehicle> vehicleGuard(_vehicle);
    _disconnectMockLink();
    QVERIFY_TRUE_WAIT(!vehicleGuard, TestTimeout::mediumMs());
    QVERIFY(!machine.vehicle());

    if (!requestOutstanding) {
        expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("No vehicle available"));
        machine.start();
    }
    QVERIFY_SIGNAL_COUNT_WAIT(finishedSpy, 1, TestTimeout::shortMs());
    verifyExpectedLogMessage();
}

UT_REGISTER_TEST(RetryableRequestMessageStateTest)
