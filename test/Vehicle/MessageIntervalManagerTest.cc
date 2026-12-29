#include "MessageIntervalManagerTest.h"

#include <chrono>

#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>

#include "APMFirmwarePlugin.h"
#include "Fixtures/VehicleTime.h"
#include "LinkConfiguration.h"
#include "MavCommandQueue.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "Vehicle.h"

void MessageIntervalManagerTest::_setMessageRate(Vehicle* vehicle, uint16_t msgId, int32_t rate)
{
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, msgId, rate);
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::longMs());
}

void MessageIntervalManagerTest::_waitIdle(Vehicle* vehicle)
{
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::longMs());
    _mockLink->clearReceivedMavCommandCounts();
}

void MessageIntervalManagerTest::_expectUnanswered(const QString& messageName, int count)
{
    for (int i = 0; i < count; i++) {
        expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg,
                         QRegularExpression(QStringLiteral("Giving up sending command after max retries: MAV_CMD_SET_MESSAGE_INTERVAL message: %1").arg(messageName)));
    }
}

void MessageIntervalManagerTest::_verifyUnanswered(int count)
{
    for (int i = 0; i < count; i++) {
        verifyExpectedLogMessage();
    }
}

void MessageIntervalManagerTest::_onlyRefusalsRemembered_data()
{
    QTest::addColumn<int>("result");
    QTest::addColumn<bool>("remembered");

    QTest::newRow("denied") << static_cast<int>(MAV_RESULT_DENIED) << true;
    QTest::newRow("unsupported") << static_cast<int>(MAV_RESULT_UNSUPPORTED) << true;
    QTest::newRow("failed") << static_cast<int>(MAV_RESULT_FAILED) << false;
    QTest::newRow("temporarilyRejected") << static_cast<int>(MAV_RESULT_TEMPORARILY_REJECTED) << false;
}

void MessageIntervalManagerTest::_onlyRefusalsRemembered()
{
    QFETCH(int, result);
    QFETCH(bool, remembered);

    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    _mockLink->setSetMessageIntervalResult(MAVLINK_MSG_ID_DEBUG, static_cast<MAV_RESULT>(result));
    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 1);

    // A command is pending as soon as it is sent, so none pending means the request was skipped
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    QCOMPARE(vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), !remembered);
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::longMs());
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), remembered ? 1 : 2);
}

void MessageIntervalManagerTest::_refusedRateOtherRateRequested()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // MAV_RESULT_DENIED can refuse just the requested interval, so a different rate is still sent
    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG, 1);
    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG, 2);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2);
}

void MessageIntervalManagerTest::_refusedRateRetriedOnRequest()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 1);

    // A retry the user asked for is sent despite the refusal. Once it is accepted the refusal is forgotten,
    // so later requests are sent too.
    _mockLink->setSetMessageIntervalResult(MAVLINK_MSG_ID_DEBUG, MAV_RESULT_ACCEPTED);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1, true /* retryRefused */);
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::longMs());
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2);

    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 3);
}

void MessageIntervalManagerTest::_refusedRateSkippedInQueue()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();

    // The refused request is dropped when it reaches the head of the queue, and the one behind it is still sent
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    _setMessageRate(vehicle, MAVLINK_MSG_ID_ATTITUDE_TARGET);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2);
}

void MessageIntervalManagerTest::_acceptedRateRequestedAgain()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // MockLink accepts SET_MESSAGE_INTERVAL for VFR_HUD; repeating the request still sends it, as
    // a vehicle reboot loses the rate
    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD);
    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2);
}

void MessageIntervalManagerTest::_acceptedRateConfirmed_data()
{
    QTest::addColumn<int>("rate");

    QTest::newRow("5Hz") << 5;
    QTest::newRow("default") << 0;
    QTest::newRow("disabled") << -1;
}

void MessageIntervalManagerTest::_acceptedRateConfirmed()
{
    QFETCH(int, rate);

    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    _mockLink->setReportMessageIntervals(true);
    QSignalSpy spy(vehicle, &Vehicle::mavlinkMsgIntervalsChanged);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, rate);
    QVERIFY_SIGNAL_COUNT_WAIT(spy, 1, TestTimeout::mediumMs());
    QCOMPARE(spy.first().at(0).toInt(), static_cast<int>(MAV_COMP_ID_AUTOPILOT1));
    QCOMPARE(spy.first().at(1).toInt(), MAVLINK_MSG_ID_VFR_HUD);
    QCOMPARE(spy.first().at(2).toInt(), rate);

    // The confirmed rate is cached, so reading it doesn't query the vehicle again
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE), TestTimeout::mediumMs());
    QCOMPARE(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD), rate);
    QVERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE));
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL), 1);
}

void MessageIntervalManagerTest::_rateChangedDuringQueryConfirmedAgain()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // The query for the first rate is left unanswered, so it is still in flight when the second rate is accepted
    auto& clock = useManualClock(ClockTarget::Commands);
    _mockLink->setReportMessageIntervals(true);
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_MESSAGE_INTERVAL);
    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD, 5);
    QTRY_COMPARE_WITH_TIMEOUT(_mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL), 1, TestTimeout::mediumMs());
    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD, 10);

    // That query's reply could have been the first rate, so the second rate gets a query of its own:
    // MockLink receives the first query's retry, then the second query
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_MESSAGE_INTERVAL, false);
    // A different controller's deadline falls between the ACK timeout and the queue's next check.
    QVERIFY(clock.schedule(this, MavCommandQueue::kAckTimeout + std::chrono::milliseconds(100), [] {}));
    QVERIFY(TestFixtures::expireAckWindow(clock));
    QVERIFY_TRUE_WAIT(
        _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL) == 3 && !vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE),
        TestTimeout::longMs());
    QCOMPARE(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD), 10);
}

void MessageIntervalManagerTest::_acceptedRatesConfirmedOneAtATime()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // MESSAGE_INTERVAL requests are left unanswered, so the first rate's confirmation is still
    // outstanding when the second rate is accepted. The second confirmation is sent after the first
    // gives up, rather than failing as a duplicate.
    auto& clock = useManualClock(ClockTarget::Commands);
    const QRegularExpression unanswered(QStringLiteral("Giving up sending command after max retries: MAV_CMD_REQUEST_MESSAGE message: MESSAGE_INTERVAL"));
    expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, unanswered);
    expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, unanswered);
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_MESSAGE_INTERVAL);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_ATTITUDE_TARGET, 1);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::mediumMs());
    const auto intervalQueries = [&] { return _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL); };
    QVERIFY(TestFixtures::expireAckWindows(clock, *_mockLink, 2 * MavCommandQueue::kMaxRetryCount, intervalQueries));
    QVERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE));
    _verifyUnanswered(2);
    _mockLink->setRequestMessageNoResponse(MAVLINK_MSG_ID_MESSAGE_INTERVAL, false);

    // An unanswered query isn't a refusal, so the next accepted rate is confirmed
    _mockLink->setReportMessageIntervals(true);
    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD, 5);
    QCOMPARE_TRUE_WAIT(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD), 5, TestTimeout::mediumMs());
}

void MessageIntervalManagerTest::_failedIntervalQueryNotRepeated()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // MockLink reports MESSAGE_INTERVAL as unsupported
    QCOMPARE(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD), 0);
    QVERIFY_TRUE_WAIT(
        _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL) == 1 && !vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE),
        TestTimeout::longMs());

    // Queries are sent in order, so a repeat for VFR_HUD would reach MockLink before the one for ATTITUDE_TARGET
    QCOMPARE(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD), 0);
    QCOMPARE(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_ATTITUDE_TARGET), 0);
    QVERIFY_TRUE_WAIT(
        _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL) >= 2 && !vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE),
        TestTimeout::longMs());
    QCOMPARE(_mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_MESSAGE_INTERVAL), 2);
}

void MessageIntervalManagerTest::_overlappingRefusalsRemembered()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // Requests made together are sent one at a time, so each refusal can be attributed
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG_VECT, 1);
    _waitIdle(vehicle);

    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG_VECT, 1);
    QVERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL));
}

void MessageIntervalManagerTest::_refusalAfterLostAckNotRemembered()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    auto& clock = useManualClock(ClockTarget::Commands);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD);

    // VFR_HUD's ack is lost, so the refusal of a SET_MESSAGE_INTERVAL sent directly afterwards is
    // matched to the VFR_HUD request. It mustn't be remembered as a refusal of VFR_HUD.
    _expectUnanswered(QStringLiteral("DEBUG"), 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL, false /* showError */, MAVLINK_MSG_ID_DEBUG, 1000000);
    QTRY_COMPARE_WITH_TIMEOUT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2, TestTimeout::mediumMs());
    TestFixtures::deliverPendingMessages(*_mockLink);
    QVERIFY(TestFixtures::expireAckWindow(clock));
    QVERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL));
    _verifyUnanswered(1);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2);

    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD, false);
    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 3);
}

void MessageIntervalManagerTest::_duplicatedRefusalNotRemembered()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // Every response arrives twice, as it can over two links. The second copy of the refusal of the direct
    // DEBUG request is matched to the VFR_HUD request sent after it. It mustn't be remembered as a refusal
    // of VFR_HUD.
    _mockLink->setDuplicateResponses(true);
    vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL, false /* showError */, MAVLINK_MSG_ID_DEBUG, 1000000);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::longMs());
    _mockLink->setDuplicateResponses(false);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 2);

    _setMessageRate(vehicle, MAVLINK_MSG_ID_VFR_HUD);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 3);
}

void MessageIntervalManagerTest::_queueContinuesAfterLostAck()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    auto& clock = useManualClock(ClockTarget::Commands);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD);

    // The unanswered request is given up after the last try, and the ones behind it are still sent. The second
    // copy of DEBUG's refusal is taken for the reply to ATTITUDE_TARGET, as when a late reply to VFR_HUD shifts
    // all the replies behind it by one.
    _mockLink->setDuplicateResponses(true);
    _expectUnanswered(QStringLiteral("VFR_HUD"), MavCommandQueue::kMaxRetryCount);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_ATTITUDE_TARGET, 1);
    QVERIFY(TestFixtures::expireAckWindows(clock, *_mockLink, MAV_CMD_SET_MESSAGE_INTERVAL, MavCommandQueue::kMaxRetryCount));
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::mediumMs());
    _verifyUnanswered(MavCommandQueue::kMaxRetryCount);
    QCOMPARE_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), MavCommandQueue::kMaxRetryCount + 2, TestTimeout::mediumMs());
    _mockLink->setDuplicateResponses(false);

    // An unanswered request isn't a refusal, and the refusals after it can't be attributed, so all are sent again
    _mockLink->clearReceivedMavCommandCounts();
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD, false);
    for (const uint16_t messageId : {MAVLINK_MSG_ID_VFR_HUD, MAVLINK_MSG_ID_DEBUG, MAVLINK_MSG_ID_ATTITUDE_TARGET}) {
        vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, messageId, 1);
    }
    QCOMPARE_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 3, TestTimeout::mediumMs());
}

void MessageIntervalManagerTest::_notSentAgainOnHighLatencyLink()
{
    QVERIFY(vehicle());
    _waitIdle(vehicle());

    LinkConfiguration* const linkConfig = _mockLink->linkConfiguration().get();
    linkConfig->setHighLatency(true);
    const auto restoreLatency = qScopeGuard([linkConfig] { linkConfig->setHighLatency(false); });
    auto& clock = useManualClock(ClockTarget::Commands);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD);
    _expectUnanswered(QStringLiteral("VFR_HUD"), 1);
    vehicle()->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);

    QTRY_COMPARE_WITH_TIMEOUT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 1, TestTimeout::mediumMs());
    TestFixtures::deliverPendingMessages(*_mockLink);
    QVERIFY(clock.advanceBy(std::chrono::minutes(2)));
    QVERIFY(vehicle()->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL));
    QVERIFY(TestFixtures::advanceToResponseCheck(clock));
    QVERIFY(!vehicle()->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL));
    _verifyUnanswered(1);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 1);
}

void MessageIntervalManagerTest::_repeatedRequestsCoalesced()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    _setMessageRate(vehicle, MAVLINK_MSG_ID_DEBUG);
    _mockLink->clearReceivedMavCommandCounts();

    auto& clock = useManualClock(ClockTarget::Commands);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD);
    _expectUnanswered(QStringLiteral("VFR_HUD"), 1);

    // While VFR_HUD waits for its ack, a request repeated behind it is queued once, with the latest rate. The
    // repeat of the refused DEBUG request keeps the retry the user asked for, so it is sent.
    _mockLink->setReportMessageIntervals(true);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL) == 1, TestTimeout::mediumMs());
    TestFixtures::deliverPendingMessages(*_mockLink);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_VFR_HUD, false);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1, true /* retryRefused */);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_DEBUG, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_ATTITUDE_TARGET, 5);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_ATTITUDE_TARGET, 10);
    // A newer VFR_HUD request makes it pointless to send the unanswered one again
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, -1);
    QVERIFY(TestFixtures::expireAckWindow(clock));
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::mediumMs());
    _verifyUnanswered(1);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 4);
    QCOMPARE_TRUE_WAIT(vehicle->getMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_ATTITUDE_TARGET), 10, TestTimeout::mediumMs());
}

void MessageIntervalManagerTest::_componentsQueuedSeparately()
{
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    _waitIdle(vehicle);

    // MockLink ignores commands to other components, so the first request stays in flight until it times out.
    // The request to the autopilot doesn't wait for it.
    auto& clock = useManualClock(ClockTarget::Commands);
    _expectUnanswered(QStringLiteral("VFR_HUD"), MavCommandQueue::kMaxRetryCount);
    vehicle->setMessageRate(MAV_COMP_ID_USER1, MAVLINK_MSG_ID_VFR_HUD, 1);
    vehicle->setMessageRate(MAV_COMP_ID_AUTOPILOT1, MAVLINK_MSG_ID_VFR_HUD, 1);
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL, MAV_COMP_ID_AUTOPILOT1) == 1, TestTimeout::mediumMs());
    QVERIFY(vehicle->isMavCommandPending(MAV_COMP_ID_USER1, MAV_CMD_SET_MESSAGE_INTERVAL));

    QTRY_VERIFY_WITH_TIMEOUT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::mediumMs());
    QVERIFY(TestFixtures::expireAckWindows(clock, *_mockLink, MAV_CMD_SET_MESSAGE_INTERVAL, MavCommandQueue::kMaxRetryCount, MAV_COMP_ID_USER1));
    QVERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_USER1, MAV_CMD_SET_MESSAGE_INTERVAL));
    _verifyUnanswered(MavCommandQueue::kMaxRetryCount);
}

void MessageIntervalManagerTest::_ardupilotRefusedRatesNotRequestedOnReinit()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    _disconnectMockLink();
    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_ARDUPILOTMEGA));
    Vehicle* vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY(vehicle);
    auto* const firmwarePlugin = qobject_cast<APMFirmwarePlugin*>(vehicle->firmwarePlugin());
    QVERIFY(firmwarePlugin);

    // MockLink refuses the three rates ArduPilot is asked for on connect, as firmware without them does
    QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL), TestTimeout::longMs());
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL, MAV_COMP_ID_AUTOPILOT1), 3);

    firmwarePlugin->initializeStreamRates(vehicle);
    QVERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_SET_MESSAGE_INTERVAL));
}

void MessageIntervalManagerTest::_pidTuningRates_data()
{
    QTest::addColumn<Vehicle::PIDTuningTelemetryMode>("mode");
    QTest::addColumn<QList<int>>("messageIds");

    QTest::newRow("rateAndAttitude") << Vehicle::ModeRateAndAttitude << QList<int>{MAVLINK_MSG_ID_ATTITUDE_QUATERNION, MAVLINK_MSG_ID_ATTITUDE_TARGET};
    QTest::newRow("velocityAndPosition") << Vehicle::ModeVelocityAndPosition << QList<int>{MAVLINK_MSG_ID_LOCAL_POSITION_NED, MAVLINK_MSG_ID_POSITION_TARGET_LOCAL_NED};
    QTest::newRow("altitudeAndAirspeed") << Vehicle::ModeAltitudeAndAirspeed << QList<int>{MAVLINK_MSG_ID_NAV_CONTROLLER_OUTPUT, MAVLINK_MSG_ID_VFR_HUD};
}

void MessageIntervalManagerTest::_pidTuningRates()
{
    QFETCH(const Vehicle::PIDTuningTelemetryMode, mode);
    QFETCH(const QList<int>, messageIds);

    QVERIFY(vehicle());
    _waitIdle(vehicle());

    _mockLink->setReportMessageIntervals(true);
    QSignalSpy spy(vehicle(), &Vehicle::mavlinkMsgIntervalsChanged);

    // Each mode raises its messages' rates, and leaving it restores the defaults
    for (const auto& [requestedMode, rate] : {std::pair{mode, 100}, std::pair{Vehicle::ModeDisabled, 0}}) {
        vehicle()->setPIDTuningTelemetryMode(requestedMode);
        QVERIFY_SIGNAL_COUNT_WAIT(spy, messageIds.count(), TestTimeout::mediumMs());
        QCOMPARE(spy.count(), messageIds.count());
        for (const int messageId : messageIds) {
            const QList<QVariant> change = spy.takeFirst();
            QCOMPARE(change.at(1).toInt(), messageId);
            QCOMPARE(change.at(2).toInt(), rate);
        }
    }
}

void MessageIntervalManagerTest::_pidTuningRatesDespiteLostRequest()
{
    QVERIFY(vehicle());
    _waitIdle(vehicle());

    auto& clock = useManualClock(ClockTarget::Commands);
    _mockLink->setReportMessageIntervals(true);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_ATTITUDE_QUATERNION);
    _expectUnanswered(QStringLiteral("ATTITUDE_QUATERNION"), 1);
    QSignalSpy spy(vehicle(), &Vehicle::mavlinkMsgIntervalsChanged);

    // Only the first request, for ATTITUDE_QUATERNION, is lost. It is sent again, so both rates are raised.
    vehicle()->setPIDTuningTelemetryMode(Vehicle::ModeRateAndAttitude);
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL) == 1, TestTimeout::mediumMs());
    TestFixtures::deliverPendingMessages(*_mockLink);
    _mockLink->setSetMessageIntervalNoAck(MAVLINK_MSG_ID_ATTITUDE_QUATERNION, false);
    QVERIFY(TestFixtures::expireAckWindow(clock));
    QVERIFY_SIGNAL_COUNT_WAIT(spy, 2, TestTimeout::mediumMs());
    _verifyUnanswered(1);
    for (const int messageId : {MAVLINK_MSG_ID_ATTITUDE_QUATERNION, MAVLINK_MSG_ID_ATTITUDE_TARGET}) {
        QCOMPARE(vehicle()->getMessageRate(MAV_COMP_ID_AUTOPILOT1, messageId), 100);
    }
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_SET_MESSAGE_INTERVAL), 3);
}

UT_REGISTER_TEST(MessageIntervalManagerTest)
