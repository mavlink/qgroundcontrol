#include "APMMotorIdentificationUITest.h"

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "Fact.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "QGCApplication.h"
#include "Vehicle.h"

UT_REGISTER_TEST(APMMotorIdentificationUITest, TestLabel::Integration)

void APMMotorIdentificationUITest::init()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    VehicleConfigUITestBase::init();
}

void APMMotorIdentificationUITest::_openMotorsPage()
{
    navigateToConfigureView();
    if (QTest::currentTestFailed()) {
        return;
    }

    (void) clickSidebarButton(QStringLiteral("vehicleConfig_comp_Motors"));
    if (QTest::currentTestFailed()) {
        return;
    }

    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("motorSetup_safetySwitch"), 5000), "Motors page safety switch not found");
}

bool APMMotorIdentificationUITest::_clickOnPage(const QString& objectName)
{
    return clickButtonScrolled(objectName, QStringLiteral("setupPage_flickable"));
}

void APMMotorIdentificationUITest::_selectPosition(int position)
{
    QQuickItem* const clickArea = findVisibleItem(_rootItem, QStringLiteral("motorIdentify_positionArea%1").arg(position));
    QVERIFY2(clickArea, "Position click area not found");
    // MouseArea has its own enabled property, separate from the one QQuickItem::isEnabled() reads
    QVERIFY_TRUE_WAIT(clickArea->property("enabled").toBool(), TestTimeout::mediumMs());
    QVERIFY(_clickOnPage(QStringLiteral("motorIdentify_position%1").arg(position)));
}

void APMMotorIdentificationUITest::_enableMotors(int throttlePercent)
{
    QVERIFY2(_clickOnPage(QStringLiteral("motorSetup_safetySwitch")), "Failed to click safety switch");
    QVERIFY(verifyChecked(QStringLiteral("motorSetup_safetySwitch"), true, QStringLiteral("after enabling motors")));

    QQuickItem* const throttleSlider = findVisibleItem(_rootItem, QStringLiteral("motorSetup_throttleSlider"));
    QVERIFY2(throttleSlider, "Throttle slider not found");
    QVERIFY(QMetaObject::invokeMethod(throttleSlider, "setValue", Q_ARG(QVariant, throttlePercent)));
}

void APMMotorIdentificationUITest::_testFixWrongMotorOrder()
{
    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        const QString context = QStringLiteral("fix wrong motor order");
                        ParameterManager* const parameterManager = vehicle->parameterManager();
                        const auto servoFunction = [parameterManager](int servo) {
                            return parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("SERVO%1_FUNCTION").arg(servo))->rawValue().toInt();
                        };

                        // MockLink's ArduCopter is a quad plus: test order A-D is Motor3, Motor1, Motor4, Motor2
                        QCOMPARE(servoFunction(1), 33);
                        QCOMPARE(servoFunction(3), 35);

                        _openMotorsPage();
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), false, context));
                        _enableMotors(10);
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), true, context));

                        QVERIFY(_clickOnPage(QStringLiteral("motorIdentify_startButton")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorSetup_allButton"), false, context));
                        QVERIFY_TRUE_WAIT(mockLink->receivedMavCommandCount(MAV_CMD_DO_MOTOR_TEST) > 0, TestTimeout::mediumMs());

                        // Motors A and B are wired to each other's ESC
                        for (const int position : {1, 0, 2, 3}) {
                            _selectPosition(position);
                            if (QTest::currentTestFailed()) {
                                return;
                            }
                        }
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel0"), QStringLiteral("B"), context));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_expectedLabel0"), QStringLiteral("Expected A"), context));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel1"), QStringLiteral("A"), context));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_expectedLabel1"), QStringLiteral("Expected B"), context));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel2"), QStringLiteral("C"), context));
                        QVERIFY(verifyVisibility(QStringLiteral("motorIdentify_expectedLabel2"), false, context));
                        QVERIFY(verifyEnabled(QStringLiteral("motorSetup_allButton"), true, context));

                        // Stopping the motors after a finished run keeps the result
                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_stopButton")));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel0"), QStringLiteral("B"), context));
                        QVERIFY(verifyVisibility(QStringLiteral("motorIdentify_applyButton"), true, context));

                        // A manual motor test powers an output, which must not be reassigned while it runs
                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_motorButton0")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_applyButton"), false, context));
                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_stopButton")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_applyButton"), true, context));

                        // ArduPilot only applies a new output function after a reboot
                        qgcApp()->resetRebootMessageDebounce();
                        expectAppMessage(QRegularExpression(QStringLiteral("Vehicle reboot required")));
                        QVERIFY(_clickOnPage(QStringLiteral("motorIdentify_applyButton")));
                        QVERIFY_TRUE_WAIT((servoFunction(1) == 35) && (servoFunction(3) == 33), TestTimeout::mediumMs());
                        verifyExpectedLogMessage();
                        QCOMPARE(servoFunction(2), 34);
                        QCOMPARE(servoFunction(4), 36);
                        QVERIFY(verifyVisibility(QStringLiteral("motorIdentify_applyButton"), false, context));
                        // Identifying again before the reboot would work from outputs the vehicle isn't using yet
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), false, context));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel0"), QStringLiteral("?"), context));

                        QVERIFY_TRUE_WAIT(!parameterManager->pendingWrites(), TestTimeout::mediumMs());
                    });
}

void APMMotorIdentificationUITest::_testStopAndSafetySwitchCancel()
{
    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        const QString context = QStringLiteral("cancel identification");

                        _openMotorsPage();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        _enableMotors(10);
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        QVERIFY(_clickOnPage(QStringLiteral("motorIdentify_startButton")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_cancelButton"), true, context));
                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_stopButton")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_cancelButton"), false, context));
                        QVERIFY(verifyEnabled(QStringLiteral("motorSetup_allButton"), true, context));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), true, context));

                        QVERIFY(_clickOnPage(QStringLiteral("motorIdentify_startButton")));
                        _selectPosition(0);
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel0"), QStringLiteral("A"), context));
                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_safetySwitch")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_cancelButton"), false, context));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), false, context));
                        QVERIFY(verifyText(QStringLiteral("motorIdentify_positionLabel0"), QStringLiteral("?"), context));
                    });
}

// ArduPilot keeps the motor of an earlier test spinning when a different motor is tested, so a manual test which is
// still running would spin a second motor during identification
void APMMotorIdentificationUITest::_testDisabledDuringManualMotorTest()
{
    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        const QString context = QStringLiteral("manual motor test");

                        _openMotorsPage();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        _enableMotors(10);
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), true, context));

                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_motorButton0")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), false, context));

                        QVERIFY(_clickOnPage(QStringLiteral("motorSetup_stopButton")));
                        QVERIFY(verifyEnabled(QStringLiteral("motorIdentify_startButton"), true, context));
                    });
}

// Rover has the same FRAME_CLASS/FRAME_TYPE values as a Copter quad plus
void APMMotorIdentificationUITest::_testNotOfferedForRover()
{
    runWithMockLink([] { return MockLink::startAPMArduRoverMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        _openMotorsPage();
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        QVERIFY(verifyVisibility(QStringLiteral("motorIdentify_startButton"), false, QStringLiteral("Rover")));
                    });
}
