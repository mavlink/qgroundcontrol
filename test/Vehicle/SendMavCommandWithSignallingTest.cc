#include "SendMavCommandWithSignallingTest.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "Fixtures/MavCommandFixtures.h"
#include "Fixtures/VehicleTime.h"
#include "MavCommandQueue.h"
#include "MockLink.h"

namespace {

bool _waitForExpectedCommandResult(QSignalSpy& spyResult, MAV_CMD expectedCommand, QList<QVariant>& arguments)
{
    const int commandResultTimeoutMs = TestTimeout::longMs();
    QElapsedTimer elapsedTimer;
    elapsedTimer.start();

    while (true) {
        const int elapsed = static_cast<int>(elapsedTimer.elapsed());
        const int remainingMs = commandResultTimeoutMs - elapsed;
        if (remainingMs <= 0) {
            return false;
        }

        if (spyResult.isEmpty() && !spyResult.wait(remainingMs)) {
            return false;
        }

        arguments = spyResult.takeFirst();
        if (arguments.count() == 5 && arguments.at(2).toInt() == expectedCommand) {
            return true;
        }

        qCDebug(UnitTestLog) << "Received response to command" << arguments.at(2).toInt() << ", ignoring, waiting for:" << expectedCommand;
    }
}

}  // namespace

void SendMavCommandWithSignallingTest::_performTestCases()
{
    // Some test cases send showError=true and get a failed result, producing showAppMessage debug logs.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("command failed|did not respond to command"));
    // No-response test cases exhaust command retries, producing MavCommandQueue warnings.
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));
    Vehicle* const vehicle = _vehicle;
    QVERIFY(vehicle);
    auto& clock = TestFixtures::useManualClock(*vehicle->_mavCmdQueue);
    for (const auto& testCase : TestFixtures::kMavCommandCases) {
        qCDebug(UnitTestLog) << "Testing command" << testCase.command;
        QSignalSpy spyResult(vehicle, &Vehicle::mavCommandResult);
        _mockLink->clearReceivedMavCommandCounts();
        vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, testCase.command, true /* showError */);
        QVERIFY(TestFixtures::expireAckWindows(clock, *_mockLink, testCase.command, testCase.ackTimeouts()));
        QList<QVariant> arguments;
        QVERIFY(_waitForExpectedCommandResult(spyResult, testCase.command, arguments));
        QCOMPARE(arguments.count(), 5);
        QCOMPARE(arguments.at(0).toInt(), vehicle->id());
        QCOMPARE(arguments.at(1).toInt(), MAV_COMP_ID_AUTOPILOT1);
        QCOMPARE(arguments.at(2).toInt(), testCase.command);
        QCOMPARE(arguments.at(3).toInt(), testCase.expectedCommandResult);
        QCOMPARE(arguments.at(4).value<Vehicle::MavCmdResultFailureCode_t>(), testCase.expectedFailureCode);
        QCOMPARE(vehicle->_findMavCommandListEntryIndex(MAV_COMP_ID_AUTOPILOT1, testCase.command), -1);
        QCOMPARE(_mockLink->receivedMavCommandCount(testCase.command), testCase.expectedSendCount);
    }
}

void SendMavCommandWithSignallingTest::_duplicateCommand()
{
    // Sending a duplicate command produces a showAppMessage debug log.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("Unable to send command"));
    Vehicle* const vehicle = _vehicle;
    QVERIFY(vehicle);
    vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE, true /* showError */);
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE) == 1, TestTimeout::shortMs());
    QSignalSpy spyResult(vehicle, &Vehicle::mavCommandResult);
    vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE, true /* showError */);
    // Duplicate command returns immediately
    QCOMPARE(spyResult.count(), 1);
    QList<QVariant> arguments = spyResult.takeFirst();
    QCOMPARE(arguments.count(), 5);
    QCOMPARE(arguments.at(0).toInt(), vehicle->id());
    QCOMPARE(arguments.at(2).toInt(), (int) MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE);
    QCOMPARE(arguments.at(3).toInt(), (int) MAV_RESULT_FAILED);
    QCOMPARE(arguments.at(4).value<Vehicle::MavCmdResultFailureCode_t>(), Vehicle::MavCmdResultFailureDuplicateCommand);
    QCOMPARE(_mockLink->receivedMavCommandCount(MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE), 1);
    QVERIFY(vehicle->_findMavCommandListEntryIndex(MAV_COMP_ID_AUTOPILOT1, MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE) != -1);
}

UT_REGISTER_TEST(SendMavCommandWithSignallingTest)
