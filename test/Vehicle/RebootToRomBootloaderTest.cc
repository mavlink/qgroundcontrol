#include "RebootToRomBootloaderTest.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "Fixtures/RAIIFixtures.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(RebootToRomBootloaderTest, TestLabel::Integration, TestLabel::Vehicle)

void RebootToRomBootloaderTest::_connect(MAV_AUTOPILOT autopilot, MAV_RESULT romBootloaderResult)
{
    // QSKIP only leaves this helper: callers check QTest::currentTestResolved() to stop on a skip as well as a failure
    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    _connectMockLink(autopilot);
    if (QTest::currentTestFailed()) {
        return;
    }
    mockLink()->setRebootToRomBootloaderResult(romBootloaderResult);
}

void RebootToRomBootloaderTest::_waitForRebootAcked()
{
    QVERIFY_TRUE_WAIT(
        !vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN),
        TestTimeout::mediumMs());
}

void RebootToRomBootloaderTest::_flushCommandQueue()
{
    // A vehicle which closed, or closes while waiting below, has no link left to flush
    QVERIFY(vehicle() && mockLink());
    // Send a tracked no-op so any further reboot command would already have reached MockLink
    mockLink()->clearReceivedMavCommandCounts();
    vehicle()->sendMavCommand(vehicle()->defaultComponentId(), MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED,
                              false /* showError */);
    QVERIFY_TRUE_WAIT(
        mockLink() && (mockLink()->receivedMavCommandCount(MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED) == 1),
        TestTimeout::mediumMs());
}

void RebootToRomBootloaderTest::_verifyRebootParams(const QSignalSpy& spy, int index, float param1, float param2,
                                                    float param3, float param4)
{
    QVERIFY(index < spy.count());
    const QList<QVariant>& args = spy.at(index);
    QCOMPARE(args.at(0).toFloat(), param1);
    QCOMPARE(args.at(1).toFloat(), param2);
    QCOMPARE(args.at(2).toFloat(), param3);
    QCOMPARE(args.at(3).toFloat(), param4);
}

void RebootToRomBootloaderTest::_apmUnsupportedFallsBackToDfuSequence()
{
    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_UNSUPPORTED);
    if (QTest::currentTestResolved()) {
        return;
    }
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    vehicle()->rebootVehicleToRomBootloader();

    // MockLink accepts the fallback sequence, which closes the vehicle
    QVERIFY_TRUE_WAIT(MultiVehicleManager::instance()->activeVehicle() == nullptr, TestTimeout::longMs());
    QCOMPARE(spyReboot.count(), 2);
    _verifyRebootParams(spyReboot, 0, REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER);
    _verifyRebootParams(spyReboot, 1, 42.0f, 24.0f, 71.0f, 99.0f);
}

void RebootToRomBootloaderTest::_apmAcceptedDoesNotFallBack()
{
    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_ACCEPTED);
    if (QTest::currentTestResolved()) {
        return;
    }
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    vehicle()->rebootVehicleToRomBootloader();

    QVERIFY_TRUE_WAIT(MultiVehicleManager::instance()->activeVehicle() == nullptr, TestTimeout::longMs());
    QCOMPARE(spyReboot.count(), 1);
    _verifyRebootParams(spyReboot, 0, REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER);
}

void RebootToRomBootloaderTest::_refusalIsReported_data()
{
    QTest::addColumn<int>("autopilot");
    QTest::addColumn<int>("romBootloaderResult");
    QTest::addColumn<int>("legacyResult");
    QTest::addColumn<QString>("message");
    QTest::addColumn<int>("commandCount");

    const QString refused = QStringLiteral("refused to reboot into the ROM bootloader");
    const QString unsupported = QStringLiteral("does not support rebooting into the ROM bootloader");

    QTest::newRow("ArduPilot failed") << static_cast<int>(MAV_AUTOPILOT_ARDUPILOTMEGA)
                                      << static_cast<int>(MAV_RESULT_FAILED) << static_cast<int>(MAV_RESULT_ACCEPTED)
                                      << refused << 1;
    // The ArduPilot DFU sequence is never sent to other firmware
    QTest::newRow("PX4 unsupported") << static_cast<int>(MAV_AUTOPILOT_PX4) << static_cast<int>(MAV_RESULT_UNSUPPORTED)
                                     << static_cast<int>(MAV_RESULT_ACCEPTED) << unsupported << 1;
    QTest::newRow("ArduPilot DFU sequence failed")
        << static_cast<int>(MAV_AUTOPILOT_ARDUPILOTMEGA) << static_cast<int>(MAV_RESULT_UNSUPPORTED)
        << static_cast<int>(MAV_RESULT_FAILED) << refused << 2;
    // ArduPilot built without DFU support
    QTest::newRow("ArduPilot DFU sequence unsupported")
        << static_cast<int>(MAV_AUTOPILOT_ARDUPILOTMEGA) << static_cast<int>(MAV_RESULT_UNSUPPORTED)
        << static_cast<int>(MAV_RESULT_UNSUPPORTED) << unsupported << 2;
}

void RebootToRomBootloaderTest::_refusalIsReported()
{
    QFETCH(int, autopilot);
    QFETCH(int, romBootloaderResult);
    QFETCH(int, legacyResult);
    QFETCH(QString, message);
    QFETCH(int, commandCount);

    _connect(static_cast<MAV_AUTOPILOT>(autopilot), static_cast<MAV_RESULT>(romBootloaderResult));
    if (QTest::currentTestResolved()) {
        return;
    }
    mockLink()->setRebootToRomBootloaderLegacyResult(static_cast<MAV_RESULT>(legacyResult));
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    expectAppMessage(QRegularExpression(message));
    vehicle()->rebootVehicleToRomBootloader();
    _waitForRebootAcked();
    verifyExpectedLogMessage();

    _flushCommandQueue();
    QCOMPARE(spyReboot.count(), commandCount);
    _verifyRebootParams(spyReboot, 0, REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER);
    if (commandCount == 2) {
        _verifyRebootParams(spyReboot, 1, 42.0f, 24.0f, 71.0f, 99.0f);
    }
    QVERIFY(MultiVehicleManager::instance()->activeVehicle());
}

void RebootToRomBootloaderTest::_armedSendsNothing()
{
    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_ACCEPTED);
    if (QTest::currentTestResolved()) {
        return;
    }
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    mockLink()->setArmed(true);
    QVERIFY_TRUE_WAIT(vehicle()->armed(), TestTimeout::mediumMs());

    expectAppMessage(QRegularExpression(QStringLiteral("Disarm the vehicle")));
    vehicle()->rebootVehicleToRomBootloader();
    verifyExpectedLogMessage();

    _flushCommandQueue();
    QCOMPARE(spyReboot.count(), 0);
}

void RebootToRomBootloaderTest::_noAckIsNotReported_data()
{
    QTest::addColumn<bool>("legacySequence");

    QTest::newRow("ROM bootloader action") << false;
    QTest::newRow("legacy DFU sequence") << true;
}

void RebootToRomBootloaderTest::_noAckIsNotReported()
{
    QFETCH(bool, legacySequence);

    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_UNSUPPORTED);
    if (QTest::currentTestResolved()) {
        return;
    }
    if (legacySequence) {
        mockLink()->setRebootToRomBootloaderLegacyResult(std::nullopt);
    } else {
        mockLink()->setRebootToRomBootloaderResult(std::nullopt);
    }
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    // A vehicle which resets on the command cannot ack it, so no app message is shown
    const TestFixtures::MavCommandAckTimeoutFixture shortAckTimeout;
    expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Giving up sending command after max retries: MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN")));
    vehicle()->rebootVehicleToRomBootloader();
    _waitForRebootAcked();
    verifyExpectedLogMessage();

    // The unanswered command is not sent again, and the DFU sequence is never sent on a guess
    _flushCommandQueue();
    _verifyRebootParams(spyReboot, 0, REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER);
    if (legacySequence) {
        QCOMPARE(spyReboot.count(), 2);
        _verifyRebootParams(spyReboot, 1, 42.0f, 24.0f, 71.0f, 99.0f);
    } else {
        QCOMPARE(spyReboot.count(), 1);
    }
    QVERIFY(MultiVehicleManager::instance()->activeVehicle());
}

void RebootToRomBootloaderTest::_apmArmedBeforeAckDoesNotFallBack()
{
    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_UNSUPPORTED);
    if (QTest::currentTestResolved()) {
        return;
    }
    // The test acks by hand, once the vehicle has armed
    mockLink()->setRebootToRomBootloaderResult(std::nullopt);
    const TestFixtures::MavCommandAckTimeoutFixture longAckTimeout(TestTimeout::longMs());
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    vehicle()->rebootVehicleToRomBootloader();
    QVERIFY_TRUE_WAIT(spyReboot.count() == 1, TestTimeout::mediumMs());
    mockLink()->setArmed(true);
    QVERIFY_TRUE_WAIT(vehicle()->armed(), TestTimeout::mediumMs());

    expectAppMessage(QRegularExpression(QStringLiteral("does not support rebooting into the ROM bootloader")));
    mavlink_message_t ack{};
    (void) mavlink_msg_command_ack_pack_chan(mockLink()->vehicleId(), vehicle()->defaultComponentId(),
                                             mockLink()->outgoingMavlinkChannel(), &ack,
                                             MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN, MAV_RESULT_UNSUPPORTED,
                                             0,   // progress
                                             0,   // result_param2
                                             0,   // target_system
                                             0);  // target_component
    mockLink()->respondWithMavlinkMessage(ack);
    _waitForRebootAcked();
    verifyExpectedLogMessage();

    _flushCommandQueue();
    QCOMPARE(spyReboot.count(), 1);
    _verifyRebootParams(spyReboot, 0, REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER);
}

void RebootToRomBootloaderTest::_repeatedRequestSendsOnce()
{
    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_ACCEPTED);
    if (QTest::currentTestResolved()) {
        return;
    }
    QSignalSpy spyReboot(mockLink(), &MockLink::rebootShutdownCommandReceived);
    QVERIFY(spyReboot.isValid());

    // The second request is dropped as a duplicate of the pending one, without an app message
    vehicle()->rebootVehicleToRomBootloader();
    vehicle()->rebootVehicleToRomBootloader();

    QVERIFY_TRUE_WAIT(MultiVehicleManager::instance()->activeVehicle() == nullptr, TestTimeout::longMs());
    QCOMPARE(spyReboot.count(), 1);
    _verifyRebootParams(spyReboot, 0, REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER);
}

void RebootToRomBootloaderTest::_acceptedRebootKeepsLinkUntilAckDelivered_data()
{
    QTest::addColumn<bool>("romBootloader");

    QTest::newRow("rebootVehicle") << false;
    QTest::newRow("rebootVehicleToRomBootloader") << true;
}

void RebootToRomBootloaderTest::_acceptedRebootKeepsLinkUntilAckDelivered()
{
    QFETCH(bool, romBootloader);

    _connect(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_RESULT_ACCEPTED);
    if (QTest::currentTestResolved()) {
        return;
    }

    // The link acks from inside its handling of the command. Closing the vehicle there frees the link while it is
    // still sending, so the close has to wait until that handling has returned to the event loop.
    struct State
    {
        bool handlingCommand = false;
        bool destroyed = false;
        bool destroyedWhileHandlingCommand = false;
    };

    const auto state = std::make_shared<State>();
    MockLink* const link = mockLink();
    (void) connect(
        link, &MockLink::rebootShutdownCommandReceived, this,
        [this, state]() {
            state->handlingCommand = true;
            (void) QMetaObject::invokeMethod(this, [state]() { state->handlingCommand = false; }, Qt::QueuedConnection);
        },
        Qt::DirectConnection);
    (void) connect(
        link, &QObject::destroyed, this,
        [state]() {
            state->destroyed = true;
            state->destroyedWhileHandlingCommand = state->handlingCommand;
        },
        Qt::DirectConnection);

    if (romBootloader) {
        vehicle()->rebootVehicleToRomBootloader();
    } else {
        vehicle()->rebootVehicle();
    }

    QVERIFY_TRUE_WAIT(state->destroyed, TestTimeout::longMs());
    QVERIFY(!state->destroyedWhileHandlingCommand);
    // A failure dump after this point must not reach a destroyed vehicle
    QVERIFY_TRUE_WAIT(!vehicle(), TestTimeout::mediumMs());
}
