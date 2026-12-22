#include "APMMotorIdentificationControllerTest.h"

#include <cmath>
#include <memory>

#include <QtTest/QSignalSpy>

#include "APMMotorIdentificationController.h"
#include "Fact.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "QGCApplication.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

UT_REGISTER_TEST(APMMotorIdentificationControllerTest, TestLabel::Integration, TestLabel::Vehicle)

void APMMotorIdentificationControllerTest::_setFrame(int frameClass, int frameType)
{
    _setParam(QStringLiteral("FRAME_CLASS"), frameClass);
    _setParam(QStringLiteral("FRAME_TYPE"), frameType);
}

void APMMotorIdentificationControllerTest::_setParam(const QString& name, int value)
{
    Fact* const fact = vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, name);
    // An unchanged value isn't sent to the vehicle, so there would be no ack to wait for
    if (fact->rawValue().toInt() == value) {
        return;
    }

    QSignalSpy ackSpy(fact, &Fact::vehicleUpdated);
    QVERIFY(ackSpy.isValid());
    // ArduPilot only applies a new frame after a reboot
    qgcApp()->resetRebootMessageDebounce();
    expectAppMessage(QRegularExpression(QStringLiteral("Vehicle reboot required")));
    fact->setRawValue(value);
    QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));
    verifyExpectedLogMessage();
}

int APMMotorIdentificationControllerTest::_intParam(const QString& name) const
{
    return vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toInt();
}

bool APMMotorIdentificationControllerTest::_lastMotorTestIs(int motor, int throttlePercent, int timeoutSecs) const
{
    mavlink_message_t message{};
    if (!mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_COMMAND_LONG, message)) {
        return false;
    }

    mavlink_command_long_t command{};
    mavlink_msg_command_long_decode(&message, &command);
    return (command.command == MAV_CMD_DO_MOTOR_TEST) && (static_cast<int>(command.param1) == motor) && (static_cast<int>(command.param2) == MOTOR_TEST_THROTTLE_PERCENT) &&
        (static_cast<int>(command.param3) == throttlePercent) && (static_cast<int>(command.param4) == timeoutSecs);
}

// Without a layout there is no way to know where the motors are, so identification isn't offered
void APMMotorIdentificationControllerTest::_noLayoutWithoutFrame()
{
    _setFrame(0, 0);

    APMMotorIdentificationController controller;
    QVERIFY(!controller.supported());
    QCOMPARE(controller.motorCount(), 0);
    QVERIFY(controller.positionAngles().isEmpty());
}

void APMMotorIdentificationControllerTest::_triSkipsTailServo()
{
    _setFrame(7, 0);

    APMMotorIdentificationController controller;
    QVERIFY(controller.supported());
    QCOMPARE(controller.motorCount(), 3);
    QCOMPARE(controller.motorTestNumber(0), 1);
    QCOMPARE(controller.motorTestNumber(1), 2);
    QCOMPARE(controller.motorTestNumber(2), 4);
}

void APMMotorIdentificationControllerTest::_minPositionGap_data()
{
    QTest::addColumn<int>("frameClass");
    QTest::addColumn<int>("frameType");
    QTest::addColumn<double>("expectedGap");

    QTest::newRow("quadX") << 1 << 1 << 90.0;
    // The closest positions of an octa V decide how large the diagram has to be
    QTest::newRow("octaV") << 3 << 2 << 22.7;
}

void APMMotorIdentificationControllerTest::_minPositionGap()
{
    QFETCH(int, frameClass);
    QFETCH(int, frameType);
    QFETCH(double, expectedGap);

    _setFrame(frameClass, frameType);

    APMMotorIdentificationController controller;
    QVERIFY(controller.supported());
    QVERIFY2(std::abs(controller.minPositionGap() - expectedGap) < 0.1, qPrintable(QString::number(controller.minPositionGap())));
}

void APMMotorIdentificationControllerTest::_identify()
{
    constexpr int throttlePercent = 10;
    constexpr int pulseDurationSecs = 1;

    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);
    QVERIFY(controller.supported());
    QCOMPARE(controller.motorCount(), 4);
    QCOMPARE(controller.positionAngles().count(), 4);
    QSignalSpy runningSpy(&controller, &APMMotorIdentificationController::runningChanged);
    QVERIFY(runningSpy.isValid());

    controller.start(throttlePercent);
    QVERIFY(controller.running());
    QCOMPARE(runningSpy.count(), 1);

    QVariantList expectedSelections;
    for (int motor = 0; motor < controller.motorCount(); motor++) {
        QCOMPARE(controller.currentMotor(), motor);
        // MockLink sees each pulse as a motor test of the current motor, which is numbered from 1
        QVERIFY_TRUE_WAIT(_lastMotorTestIs(motor + 1, throttlePercent, pulseDurationSecs), TestTimeout::mediumMs());

        controller.selectPosition(motor);
        expectedSelections.append(motor);
        QCOMPARE(controller.selectedPositions(), expectedSelections);
    }
    QVERIFY_TRUE_WAIT(_lastMotorTestIs(controller.motorCount(), 0, 0), TestTimeout::mediumMs());

    QVERIFY(controller.complete());
    QVERIFY(!controller.running());
    QCOMPARE(controller.currentMotor(), -1);
    QCOMPARE(runningSpy.count(), 2);
    QVERIFY(controller.orderCorrect());
    QVERIFY(controller.remapChanges().isEmpty());
}

void APMMotorIdentificationControllerTest::_ignoresUnavailablePositions()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);
    QSignalSpy selectionsSpy(&controller, &APMMotorIdentificationController::selectedPositionsChanged);
    QVERIFY(selectionsSpy.isValid());

    controller.selectPosition(0);
    QVERIFY(selectionsSpy.isEmpty());

    controller.start(10);
    selectionsSpy.clear();
    controller.selectPosition(-1);
    controller.selectPosition(controller.motorCount());
    QVERIFY(selectionsSpy.isEmpty());

    controller.selectPosition(2);
    controller.selectPosition(2);
    QCOMPARE(selectionsSpy.count(), 1);
    QCOMPARE(controller.selectedPositions(), QVariantList{2});
    QCOMPARE(controller.currentMotor(), 1);

    controller.cancel();
}

// In the gap before the next motor's first pulse nothing is spinning, so a selection there would be a guess
void APMMotorIdentificationControllerTest::_ignoresSelectionBeforeMotorPulsed()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    // Long enough that the second motor isn't pulsed during the test
    controller.setPulseIntervalMs(TestTimeout::longMs());

    controller.start(10);
    QVERIFY(controller.motorPulsing());
    controller.selectPosition(0);
    QCOMPARE(controller.currentMotor(), 1);
    QVERIFY(!controller.motorPulsing());

    controller.selectPosition(1);
    QCOMPARE(controller.selectedPositions(), QVariantList{0});
    QCOMPARE(controller.currentMotor(), 1);

    controller.cancel();
}

void APMMotorIdentificationControllerTest::_cancelStopsPulsingMotor()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);

    controller.start(10);
    controller.selectPosition(0);
    QVERIFY_TRUE_WAIT(_lastMotorTestIs(2, 10, 1), TestTimeout::mediumMs());

    controller.cancel();
    QVERIFY(!controller.running());
    QVERIFY(controller.selectedPositions().isEmpty());
    QVERIFY_TRUE_WAIT(_lastMotorTestIs(2, 0, 0), TestTimeout::mediumMs());
}

void APMMotorIdentificationControllerTest::_startRejectsInvalidThrottle()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;

    expectLogMessage("AutoPilotPlugins.APMMotorIdentificationController", QtWarningMsg, QRegularExpression(QStringLiteral("Invalid throttle")));
    controller.start(0);
    verifyExpectedLogMessage();

    QVERIFY(!controller.running());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_MOTOR_TEST), 0);
}

void APMMotorIdentificationControllerTest::_cancelsWhenMotorTestRejected()
{
    _setFrame(1, 1);
    mockLink()->setMotorTestRejected(true);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);

    expectLogMessage("AutoPilotPlugins.APMMotorIdentificationController", QtWarningMsg, QRegularExpression(QStringLiteral("Motor test failed")));
    expectAppMessage(QRegularExpression(QStringLiteral("Motor identification stopped")));
    controller.start(10);
    QVERIFY_TRUE_WAIT(!controller.running(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

void APMMotorIdentificationControllerTest::_cancelsOnCommunicationLost()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);
    controller.start(10);
    controller.selectPosition(0);
    QVERIFY(controller.running());

    emit vehicle() -> vehicleLinkManager()->communicationLostChanged(true);
    QVERIFY(!controller.running());
    QVERIFY(controller.selectedPositions().isEmpty());
}

// Without a primary link the stop command fails while it is being sent. Handling that failure must not cancel again.
void APMMotorIdentificationControllerTest::_cancelWithoutPrimaryLink()
{
    _setFrame(1, 1);

    auto controller = std::make_unique<APMMotorIdentificationController>();
    // Long enough that no pulse is sent after the link has gone
    controller->setPulseIntervalMs(TestTimeout::longMs());
    controller->start(10);
    QVERIFY(controller->running());

    bool cancelled = false;
    VehicleLinkManager* const vehicleLinkManager = vehicle()->vehicleLinkManager();
    (void) connect(vehicleLinkManager, &VehicleLinkManager::primaryLinkChanged, controller.get(), [&cancelled, &controller, vehicleLinkManager]() {
        if (vehicleLinkManager->primaryLink().expired()) {
            controller->cancel();
            cancelled = true;
        }
    });

    _disconnectMockLink();
    if (!cancelled) {
        // Still holds the deleted vehicle, so it can't be destroyed safely
        (void) controller.release();
    }
    QVERIFY(cancelled);
    QVERIFY(!controller->running());
}

void APMMotorIdentificationControllerTest::_rejectsStartAndRemapWhileRunning()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);
    controller.start(10);
    controller.selectPosition(1);
    QCOMPARE(controller.currentMotor(), 1);

    expectLogMessage("AutoPilotPlugins.APMMotorIdentificationController", QtWarningMsg, QRegularExpression(QStringLiteral("Unable to start identification")));
    controller.start(10);
    verifyExpectedLogMessage();
    QCOMPARE(controller.currentMotor(), 1);
    QCOMPARE(controller.selectedPositions(), QVariantList{1});

    expectLogMessage("AutoPilotPlugins.APMMotorIdentificationController", QtWarningMsg, QRegularExpression(QStringLiteral("Identification not complete")));
    controller.remapMotors();
    verifyExpectedLogMessage();
    QVERIFY(controller.running());
    QCOMPARE(_intParam(QStringLiteral("SERVO1_FUNCTION")), 33);

    controller.cancel();
}

void APMMotorIdentificationControllerTest::_destructorStopsPulsingMotor()
{
    _setFrame(1, 1);

    {
        APMMotorIdentificationController controller;
        controller.setPulseIntervalMs(50);
        controller.start(10);
        QVERIFY_TRUE_WAIT(_lastMotorTestIs(1, 10, 1), TestTimeout::mediumMs());
    }
    QVERIFY_TRUE_WAIT(_lastMotorTestIs(1, 0, 0), TestTimeout::mediumMs());
}

void APMMotorIdentificationControllerTest::_remapMotors()
{
    _setFrame(1, 1);
    QCOMPARE(_intParam(QStringLiteral("SERVO1_FUNCTION")), 33);
    QCOMPARE(_intParam(QStringLiteral("SERVO4_FUNCTION")), 36);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);
    QVERIFY(controller.supported());
    QCOMPARE(controller.motorCount(), 4);

    // Motors A and B are wired to each other's ESC
    const QList<int> positions{1, 0, 2, 3};
    controller.start(10);
    for (int motor = 0; motor < positions.count(); motor++) {
        QCOMPARE(controller.currentMotor(), motor);
        QVERIFY_TRUE_WAIT(controller.motorPulsing(), TestTimeout::mediumMs());
        controller.selectPosition(positions[motor]);
    }
    QVERIFY(controller.complete());
    QVERIFY(!controller.orderCorrect());
    QCOMPARE(controller.remapChanges(), (QStringList{QStringLiteral("SERVO1_FUNCTION: Motor 1 to Motor 4"), QStringLiteral("SERVO4_FUNCTION: Motor 4 to Motor 1")}));

    ParameterManager* const parameterManager = vehicle()->parameterManager();
    QSignalSpy servo1Spy(parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("SERVO1_FUNCTION")), &Fact::vehicleUpdated);
    QSignalSpy servo4Spy(parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("SERVO4_FUNCTION")), &Fact::vehicleUpdated);
    controller.remapMotors();
    QVERIFY_TRUE_WAIT((servo1Spy.count() > 0) && (servo4Spy.count() > 0), TestTimeout::mediumMs());
    QCOMPARE(_intParam(QStringLiteral("SERVO1_FUNCTION")), 36);
    QCOMPARE(_intParam(QStringLiteral("SERVO2_FUNCTION")), 34);
    QCOMPARE(_intParam(QStringLiteral("SERVO3_FUNCTION")), 35);
    QCOMPARE(_intParam(QStringLiteral("SERVO4_FUNCTION")), 33);
    QVERIFY(!controller.complete());
    QVERIFY(controller.remapChanges().isEmpty());
}

// ArduPilot applies a changed output function while running, so a remap must not happen under a powered motor
void APMMotorIdentificationControllerTest::_remapRejectedWhileArmed()
{
    _setFrame(1, 1);

    APMMotorIdentificationController controller;
    controller.setPulseIntervalMs(50);
    controller.start(10);
    for (const int position : {1, 0, 2, 3}) {
        QVERIFY_TRUE_WAIT(controller.motorPulsing(), TestTimeout::mediumMs());
        controller.selectPosition(position);
    }
    QVERIFY(controller.complete());

    vehicle()->setArmed(true, false);
    QVERIFY_TRUE_WAIT(vehicle()->armed(), TestTimeout::mediumMs());

    expectLogMessage("AutoPilotPlugins.APMMotorIdentificationController", QtWarningMsg, QRegularExpression(QStringLiteral("Unable to remap motors while armed")));
    controller.remapMotors();
    verifyExpectedLogMessage();
    QVERIFY(controller.complete());
    QCOMPARE(_intParam(QStringLiteral("SERVO1_FUNCTION")), 33);
    QCOMPARE(_intParam(QStringLiteral("SERVO4_FUNCTION")), 36);

    vehicle()->setArmed(false, false);
    QVERIFY_TRUE_WAIT(!vehicle()->armed(), TestTimeout::mediumMs());
}
