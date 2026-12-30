#include "PX4SensorsCalibrationUITest.h"

#include <chrono>

#include <QtCore/QElapsedTimer>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "Fixtures/VehicleTime.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "SensorsComponentController.h"
#include "Vehicle.h"

UT_REGISTER_TEST(PX4SensorsCalibrationUITest)

namespace {

using Px4Side = PX4SensorsItems::Side;

constexpr const Px4Side& kFirstSide = PX4SensorsItems::kSides[0];

}  // namespace

void PX4SensorsCalibrationUITest::_navigateToSensorsPanel()
{
    QVERIFY_NO_FAILURE(navigateToConfigureView());

    QQuickItem* sensorsBtn = clickSidebarButton(QStringLiteral("vehicleConfig_comp_Sensors"));
    QVERIFY_NO_FAILURE();

    // The Sensors page is a single page without a section tree
    QVERIFY2(!sensorsBtn->property("expanded").toBool(), "Sensors button expanded a section tree");

    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_calibrateCompass")), "Calibrate Compass button not found after opening Sensors page");

    // The prerequisite-setup message panel ("%1 setup must be completed prior to %2
    // setup.") must not be shown: SYS_AUTOSTART is preserved across the param reset
    // so Airframe setup remains complete
    QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_messagePanel"), 0), "Prerequisite setup message panel shown instead of Sensors page");
}

void PX4SensorsCalibrationUITest::_verifyCalibrated(const QString& calibratedRow)
{
    // The top-level Sensors component button shows whether setup is complete
    QVERIFY(verifyProperty(QStringLiteral("vehicleConfig_comp_Sensors"), "setupComplete", false, calibratedRow));

    // A calibration row is "ok" once calibrated and "needs" until then
    const QStringList rows{QStringLiteral("compass"), QStringLiteral("gyro"), QStringLiteral("accel")};
    for (const QString& row : rows) {
        QVERIFY(verifyProperty(QStringLiteral("sensors_row_") + row, "calibrationState", (row == calibratedRow) ? QStringLiteral("ok") : QStringLiteral("needs"), calibratedRow));
    }
}

void PX4SensorsCalibrationUITest::_openSensorsPage(Vehicle* vehicle)
{
    QVERIFY_NO_FAILURE(resetParamsToFirmwareDefaults(vehicle, QStringLiteral("CAL_MAG0_ID")));

    QVERIFY_NO_FAILURE(_navigateToSensorsPanel());

    _verifyCalibrated({});
}

void PX4SensorsCalibrationUITest::_testOrientationCalibration_data()
{
    QTest::addColumn<QString>("button");
    QTest::addColumn<QString>("row");
    QTest::addColumn<bool>("rotating");     ///< The vehicle is turned on each side, and not held still
    QTest::addColumn<bool>("needsReboot");  ///< Before the vehicle uses the result

    QTest::newRow("compass") << "sensorsSetup_calibrateCompass" << "compass" << true << true;
    QTest::newRow("accel") << "sensorsSetup_calibrateAccel" << "accel" << false << false;
}

void PX4SensorsCalibrationUITest::_testOrientationCalibration()
{
    QFETCH(QString, button);
    QFETCH(QString, row);
    QFETCH(bool, rotating);
    QFETCH(bool, needsReboot);

    runWithMockLink(
        [] { return MockLink::startPX4MockLink(); },
        [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
            QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));
            const PX4SensorsItems sensors = _sensors();

            // MockLink responds with "[cal] calibration started", which makes all sides visible and not yet visited
            mockLink->enableManualCalibration();
            QVERIFY_NO_FAILURE(sensors.startCalibration(button));
            QVERIFY_NO_FAILURE(sensors.verifyAllSides(SensorsComponentController::SideCalStateIncomplete));
            QVERIFY_NO_FAILURE(sensors.verifyCounter(QStringLiteral("0 of 6 sides done")));
            QVERIFY(sensors.visibleItem(QStringLiteral("sensorsSetup_cancelCalibration")));

            const QPointer<SensorsComponentController> controller = sensors.panelController();
            QVERIFY2(controller, "Calibration panel not visible during calibration");
            const auto progress = [&] { return controller ? controller->property("calibrationProgress").toDouble() : -1.0; };
            QVERIFY2(qFuzzyIsNull(progress()), "Progress not at 0 at calibration start");

            double lastProgress = 0.0;
            for (int i = 0; i < MockLinkPX4Calibration::kSideCount; i++) {
                const Px4Side& side = PX4SensorsItems::kSides[i];
                mockLink->setCalibrationPose(side.pose);
                TestFixtures::advanceCalibration(*mockLink);
                QVERIFY_NO_FAILURE(sensors.verifySide(side, SensorsComponentController::SideCalStateInProgress));
                QVERIFY_NO_FAILURE(sensors.verifyStage(side, rotating));

                TestFixtures::advanceCalibration(*mockLink, MockLinkPX4Calibration::kTicksPerSide);
                for (int done = 0; done <= i; done++) {
                    QVERIFY_NO_FAILURE(sensors.verifySide(PX4SensorsItems::kSides[done], SensorsComponentController::SideCalStateCompleted));
                }

                const double progressNow = progress();
                QVERIFY2(progressNow > lastProgress, qPrintable(QStringLiteral("Progress did not advance after side %1: %2 -> %3").arg(i).arg(lastProgress).arg(progressNow)));
                lastProgress = progressNow;

                // The last side reports the result instead
                const int sidesDone = i + 1;
                if (sidesDone < MockLinkPX4Calibration::kSideCount) {
                    QVERIFY_NO_FAILURE(sensors.verifyCounter(QStringLiteral("%1 of 6 sides done").arg(sidesDone)));

                    // The compass progresses while the vehicle turns. For the accelerometer the firmware reports 17% jumps
                    // after each side, see PX4's accel_calibration_worker().
                    constexpr double sideCount = MockLinkPX4Calibration::kSideCount;
                    const double lowest = rotating ? ((sidesDone - 1) / sideCount) : ((0.17 * sidesDone) - 0.005);
                    const double highest = rotating ? ((sidesDone / sideCount) + 0.01) : ((0.17 * sidesDone) + 0.005);
                    QVERIFY2(
                        (progressNow >= lowest) && (progressNow <= highest), qPrintable(QStringLiteral("Unexpected progress after %1 sides: %2").arg(sidesDone).arg(progressNow)));
                }
            }

            TestFixtures::advanceCalibration(*mockLink, MockLinkPX4Calibration::kTicksToFinish);
            QVERIFY_TRUE_WAIT(qFuzzyCompare(progress(), 1.0), TestTimeout::mediumMs());
            QVERIFY_NO_FAILURE(sensors.verifyCounter(QStringLiteral("Calibrated")));
            QVERIFY_NO_FAILURE(sensors.verifyHidden(QStringLiteral("sensorsSetup_cancelCalibration")));
            QCOMPARE(vehicle->rebootRequired(), needsReboot);
            QVERIFY(sensors.verifyVisibility(QStringLiteral("sensorsSetup_rebootVehicle"), needsReboot, row));

            // The sides stay completed once the parameters were read again
            QVERIFY_NO_FAILURE(waitForParameterUpdates(vehicle));
            QVERIFY_NO_FAILURE(sensors.verifyAllSides(SensorsComponentController::SideCalStateCompleted));

            // Done dismisses the calibration panel and brings the rows back, of which only this one is calibrated
            QVERIFY2(sensors.clickButton(QStringLiteral("sensorsSetup_dismissCalibration")), "Failed to click Done");
            QVERIFY_NO_FAILURE(sensors.verifyHidden(QStringLiteral("sensors_calibrationPanel")));
            _verifyCalibrated(row);
        });
}

void PX4SensorsCalibrationUITest::_testOrientationCalibrationCancel_data()
{
    _addOrientationButtons();
}

void PX4SensorsCalibrationUITest::_testOrientationCalibrationCancel()
{
    QFETCH(QString, button);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));
                        const PX4SensorsItems sensors = _sensors();
                        QVERIFY_NO_FAILURE(_startFirstSide(*mockLink, button));

                        // Cancel mid-calibration: MockLink responds with "[cal] calibration cancelled"
                        const QString cancelName = QStringLiteral("sensorsSetup_cancelCalibration");
                        QVERIFY2(sensors.clickButton(cancelName), "Failed to click Cancel");
                        QVERIFY_NO_FAILURE(sensors.verifyHidden(cancelName));

                        // The results are discarded
                        QVERIFY2(sensors.visibleItem(button), "Calibrate button not available after cancel");
                        QVERIFY_NO_FAILURE(waitForParameterUpdates(vehicle));
                        QVERIFY_NO_FAILURE(_verifyCalibrated({}));

                        // Opening the calibration again starts from level, not from the side the cancelled one was on,
                        // which is neither red nor green
                        QVERIFY_NO_FAILURE(sensors.click(button));
                        QVERIFY_NO_FAILURE(sensors.verifySide(kFirstSide, SensorsComponentController::SideCalStateIdle));
                        QVERIFY(sensors.verifyProperty(QStringLiteral("sensorsCal_stage"), "side", QStringLiteral("level"), QStringLiteral("ready screen after cancel")));
                        sensors.click(QStringLiteral("sensorsSetup_closeCalibration"));
                    });
}

void PX4SensorsCalibrationUITest::_addOrientationButtons()
{
    QTest::addColumn<QString>("button");

    QTest::newRow("compass") << "sensorsSetup_calibrateCompass";
    QTest::newRow("accel") << "sensorsSetup_calibrateAccel";
}

void PX4SensorsCalibrationUITest::_startFirstSide(MockLink& mockLink, const QString& button)
{
    mockLink.enableManualCalibration();
    QVERIFY_NO_FAILURE(_sensors().startCalibration(button));

    mockLink.setCalibrationPose(kFirstSide.pose);
    TestFixtures::advanceCalibration(mockLink);
    _sensors().verifySide(kFirstSide, SensorsComponentController::SideCalStateInProgress);
}

void PX4SensorsCalibrationUITest::_testInlineCalibration_data()
{
    QTest::addColumn<QString>("row");
    QTest::addColumn<QString>("resultParam");  ///< Changed by the simulated firmware when the calibration succeeds
    QTest::addColumn<QString>("failureText");

    QTest::newRow("baro") << "baro" << "CAL_BARO0_ID" << "No GPS data arrived";
    QTest::newRow("level") << "level" << "SENS_BOARD_X_OFF" << "The vehicle moved";
    QTest::newRow("gyro") << "gyro" << "CAL_GYRO0_ID" << "The vehicle moved";
}

void PX4SensorsCalibrationUITest::_testInlineCalibration()
{
    QFETCH(QString, row);
    QFETCH(QString, resultParam);
    QFETCH(QString, failureText);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));

                        ParameterManager* params = vehicle->parameterManager();
                        if (row == QStringLiteral("level")) {
                            // The level horizon calibration needs the gyroscope and accelerometer calibrated first
                            params->getParameter(ParameterManager::defaultComponentId, QStringLiteral("CAL_GYRO0_ID"))->setRawValue(1);
                            params->getParameter(ParameterManager::defaultComponentId, QStringLiteral("CAL_ACC0_ID"))->setRawValue(1);
                        }

                        const QString button = QStringLiteral("sensorsSetup_calibrate") + row.at(0).toUpper() + row.mid(1);
                        const auto setFails = [&](bool fails) {
                            mockLink->setBaroCalibrationFails(fails);
                            mockLink->setLevelCalibrationFails(fails);
                            mockLink->setGyroCalibrationFails(fails);
                        };
                        const auto statusText = [&] { return _sensors().rowStatus(row); };

                        // The calibration runs in its row: no confirmation dialog and no calibration panel
                        mockLink->enableManualCalibration();
                        setFails(true);
                        QVERIFY_NO_FAILURE(_sensors().click(button));
                        QVERIFY2(!dialogVisible({}), "Calibration asked for confirmation");
                        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_cancelCalibration"), 0), "Calibration opened the calibration panel");

                        TestFixtures::advanceCalibration(*mockLink, MockLinkPX4Calibration::kTicksToFinish);
                        QVERIFY2(QTest::qWaitFor([&] { return statusText() == QStringLiteral("Calibration failed"); }, TestTimeout::longMs()),
                                 qPrintable(QStringLiteral("Row status is '%1'").arg(statusText())));
                        QQuickItem* hint = findVisibleItem(_rootItem, QStringLiteral("sensors_hint_") + row);
                        QVERIFY2(hint && hint->property("text").toString().contains(failureText), "Failure reason not shown in the row");
                        QQuickItem* retry = findVisibleItem(_rootItem, button);
                        QVERIFY(retry);
                        QCOMPARE(retry->property("text").toString(), QStringLiteral("Retry"));
                        QVERIFY2(retry->property("enabled").toBool(), "Retry is not enabled");

                        // Retrying succeeds once the vehicle can calibrate
                        Fact* result = params->getParameter(ParameterManager::defaultComponentId, resultParam);
                        QVERIFY(result);
                        const QVariant before = result->rawValue();
                        setFails(false);
                        QVERIFY(clickButton(button));
                        TestFixtures::advanceCalibration(*mockLink, MockLinkPX4Calibration::kTicksToFinish);
                        QVERIFY2(QTest::qWaitFor([&] { return statusText() == QStringLiteral("Calibrated"); }, TestTimeout::longMs()),
                                 qPrintable(QStringLiteral("Row status after retry is '%1'").arg(statusText())));
                        // The parameter refresh after the calibration finishes is asynchronous
                        QVERIFY2(QTest::qWaitFor([&] { return result->rawValue() != before; }, TestTimeout::longMs()), "The calibration result was not stored");
                        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_cancelCalibration"), 0), "Calibration panel shown after calibrating");
                    });
}

void PX4SensorsCalibrationUITest::_testInlineCalibrationCancel()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));

                        const QString button = QStringLiteral("sensorsSetup_calibrateGyro");
                        const auto buttonItem = [&] { return findVisibleItem(_rootItem, button, 0); };
                        const auto statusText = [&] { return _sensors().rowStatus(QStringLiteral("gyro")); };

                        // A guided panel left open on its ready screen must not stay up while a row calibrates
                        QVERIFY_NO_FAILURE(_sensors().click(QStringLiteral("sensorsSetup_calibrateAccel")));
                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_startCalibration")), "Ready screen not shown");

                        // The panel loads its picture after it opens and moves the rows below it, so wait for the row to stop
                        // moving before scrolling to it
                        QPointF lastPosition;
                        QElapsedTimer stillFor;
                        QVERIFY2(QTest::qWaitFor(
                                     [&] {
                                         QQuickItem* item = buttonItem();
                                         if (!item) {
                                             return false;
                                         }
                                         const QPointF position = item->mapToScene(QPointF());
                                         if (!stillFor.isValid() || position != lastPosition) {
                                             lastPosition = position;
                                             stillFor.start();
                                         }
                                         return stillFor.elapsed() >= 500;
                                     },
                                     TestTimeout::longMs()),
                                 "The page kept moving after the panel opened");

                        // The simulated firmware keeps calibrating until it is told to stop
                        mockLink->enableManualCalibration();
                        QVERIFY_NO_FAILURE(_sensors().click(button));
                        QVERIFY2(QTest::qWaitFor(
                                     [&] {
                                         QQuickItem* item = buttonItem();
                                         return item && item->property("text").toString() == QStringLiteral("Cancel") && item->property("enabled").toBool();
                                     },
                                     TestTimeout::mediumMs()),
                                 "The row does not offer Cancel while calibrating");
                        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_startCalibration"), 0), "The ready screen stayed up while the row calibrated");
                        QQuickItem* alternate = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_calibrateCompassAlternate"), 0);
                        QVERIFY2(alternate && !alternate->property("enabled").toBool(), "Large vehicle calibration is available while a row calibrates");
                        QQuickItem* orientationRow = findVisibleItem(_rootItem, QStringLiteral("sensors_row_autopilot"), 0);
                        QVERIFY2(orientationRow && !orientationRow->property("enabled").toBool(), "Parameters can be edited while a row calibrates");

                        // Closing the panel moved the page, so scroll to the row again
                        QVERIFY_NO_FAILURE(_sensors().click(button));

                        // Cancelling is not a failure: the row goes back to idle and can start again
                        QVERIFY2(QTest::qWaitFor(
                                     [&] {
                                         QQuickItem* item = buttonItem();
                                         return item && item->property("text").toString() == QStringLiteral("Calibrate") && item->property("enabled").toBool();
                                     },
                                     TestTimeout::longMs()),
                                 "The row did not return to Calibrate after Cancel");
                        QVERIFY2(statusText() != QStringLiteral("Calibration failed") && statusText() != QStringLiteral("Calibrating…"),
                                 qPrintable(QStringLiteral("Row status after Cancel is '%1'").arg(statusText())));
                        QVERIFY2(QTest::qWaitFor([&] { return orientationRow->property("enabled").toBool(); }, TestTimeout::mediumMs()),
                                 "Parameters stay locked after the calibration was cancelled");
                        waitForParameterUpdates(vehicle);
                    });
}

void PX4SensorsCalibrationUITest::_testPageTabs()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        Q_UNUSED(mockLink);
                        QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));

                        const QString calibrationRow = QStringLiteral("sensors_row_gyro");
                        const QString advancedRow = QStringLiteral("sensors_row_reset");
                        QVERIFY2(findVisibleItem(_rootItem, calibrationRow, 0), "Calibration row not shown on the Calibration tab");
                        QVERIFY2(!findVisibleItem(_rootItem, advancedRow, 0), "Advanced row shown on the Calibration tab");

                        QVERIFY2(clickButton(QStringLiteral("sensors_tab_advanced")), "Failed to click the Advanced tab");
                        QVERIFY2(findVisibleItem(_rootItem, advancedRow), "Advanced row not shown on the Advanced tab");
                        QVERIFY_NO_FAILURE(_sensors().verifyHidden(calibrationRow));

                        QVERIFY2(clickButton(QStringLiteral("sensors_tab_calibration")), "Failed to click the Calibration tab");
                        QVERIFY2(findVisibleItem(_rootItem, calibrationRow), "Calibration row not shown after returning to the Calibration tab");
                        QVERIFY_NO_FAILURE(_sensors().verifyHidden(advancedRow));
                    });
}

void PX4SensorsCalibrationUITest::_testOrientationCalibrationFailure_data()
{
    _addOrientationButtons();
}

void PX4SensorsCalibrationUITest::_testOrientationCalibrationFailure()
{
    QFETCH(QString, button);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));
                        const PX4SensorsItems sensors = _sensors();
                        const QString context = QStringLiteral("failed calibration");
                        const QString logText = QStringLiteral("sensorsCal_logText");
                        const QString logToggle = QStringLiteral("sensorsCal_logToggle");

                        // One side is under way when the firmware gives up. It stops then, so a new request is accepted.
                        QVERIFY_NO_FAILURE(_startFirstSide(*mockLink, button));
                        QVERIFY2(mockLink->failCalibration(), "No calibration was running");

                        // The failure shows in the panel without a message box, and nothing is kept
                        QVERIFY(sensors.verifyText(QStringLiteral("sensorsCal_calloutTitle"), QStringLiteral("Calibration failed"), context));
                        QVERIFY_NO_FAILURE(sensors.verifyCounter(QStringLiteral("Failed")));
                        QVERIFY2(sensors.visibleItem(logText), "The log is not shown after the failure");
                        QVERIFY_NO_FAILURE(sensors.click(logToggle));
                        QVERIFY_NO_FAILURE(sensors.verifyHidden(logText));
                        QVERIFY_NO_FAILURE(sensors.click(logToggle));
                        QVERIFY2(sensors.visibleItem(logText), "The log is not shown after Show log");
                        QVERIFY_NO_FAILURE(sensors.verifySide(kFirstSide, SensorsComponentController::SideCalStateIdle));
                        QVERIFY2(!dialogVisible({}), "The failure opened a message box");

                        // Retry starts the whole calibration again, from the first side
                        QVERIFY_NO_FAILURE(sensors.click(QStringLiteral("sensorsSetup_retryCalibration")));
                        QVERIFY_NO_FAILURE(sensors.verifySide(kFirstSide, SensorsComponentController::SideCalStateIncomplete));
                        QVERIFY_NO_FAILURE(sensors.verifyCounter(QStringLiteral("0 of 6 sides done")));

                        // Leave the calibration cancelled, as the other tests do
                        QVERIFY2(sensors.clickButton(QStringLiteral("sensorsSetup_cancelCalibration")), "Failed to click Cancel");
                        QVERIFY_NO_FAILURE(sensors.verifyHidden(QStringLiteral("sensorsSetup_cancelCalibration")));

                        waitForParameterUpdates(vehicle);
                    });
}

void PX4SensorsCalibrationUITest::_testLargeVehicleCalibration()
{
    runWithMockLink(
        [] { return MockLink::startPX4MockLink(); },
        [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
            QVERIFY_NO_FAILURE(_openSensorsPage(vehicle));

            // The compass row's large vehicle option opens the ready screen with the form open
            QVERIFY_NO_FAILURE(_sensors().click(QStringLiteral("sensorsSetup_calibrateCompassAlternate")));
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_startCalibration")), "Ready screen not shown");
            QQuickItem* calibrate = findVisibleItem(_rootItem, QStringLiteral("sensorsCal_largeVehicleCalibrate"));
            QVERIFY2(calibrate, "Large vehicle form not open");

            auto* const controller = _sensors().panelController();
            QVERIFY(controller);
            auto& clock = TestFixtures::useManualClock(*controller);

            // MockLink has a 3D GPS fix, which the calibration needs
            QVERIFY2(QTest::qWaitFor([&] { return calibrate->property("enabled").toBool(); }, TestTimeout::mediumMs()), "Calibrate is not enabled with a GPS fix");
            // The vehicle refuses the command, as it does when armed: the form says so at once and Calibrate can be
            // used again
            mockLink->setLargeVehicleCalibrationRejected(true);
            QVERIFY_NO_FAILURE(_sensors().click(QStringLiteral("sensorsCal_largeVehicleCalibrate")));
            QQuickItem* hint = findVisibleItem(_rootItem, QStringLiteral("sensorsCal_largeVehicleHint"));
            QVERIFY2(hint, "No message after the vehicle refused the calibration");
            QVERIFY2(QTest::qWaitFor([&] { return hint->property("text").toString().startsWith(QStringLiteral("The vehicle did not accept")); }, TestTimeout::mediumMs()),
                     qPrintable(QStringLiteral("Result is '%1'").arg(hint->property("text").toString())));
            QVERIFY2(QTest::qWaitFor([&] { return calibrate->property("enabled").toBool(); }, TestTimeout::mediumMs()), "Calibrate is not available after the refusal");
            QCOMPARE(clock.pendingCount(), 0);
            mockLink->setLargeVehicleCalibrationRejected(false);

            // The vehicle never reports a result: the form shows it is waiting, then says so, and Calibrate can be used
            // again
            QVERIFY_NO_FAILURE(_sensors().click(QStringLiteral("sensorsCal_largeVehicleCalibrate")));
            QVERIFY2(QTest::qWaitFor([&] { return hint->property("text").toString() == QStringLiteral("Calibrating…"); }, TestTimeout::mediumMs()),
                     qPrintable(QStringLiteral("Result is '%1'").arg(hint->property("text").toString())));
            QVERIFY2(!calibrate->property("enabled").toBool(), "Calibrate is available while waiting for the vehicle");
            QQuickItem* orientationRow = findVisibleItem(_rootItem, QStringLiteral("sensorsCal_orientationRow"), 0);
            QVERIFY2(orientationRow && !orientationRow->property("enabled").toBool(), "The orientation can be changed while waiting for the vehicle");
            QVERIFY_TRUE_WAIT(!vehicle->isMavCommandPending(vehicle->defaultComponentId(), MAV_CMD_FIXED_MAG_CAL_YAW), TestTimeout::mediumMs());
            QVERIFY(clock.advanceBy(std::chrono::milliseconds(4999)));
            QVERIFY(controller->largeVehicleCalibrationPending());
            QVERIFY(clock.advanceBy(std::chrono::milliseconds(1)));
            QVERIFY2(QTest::qWaitFor([&] { return hint->property("text").toString().startsWith(QStringLiteral("No result")); }, TestTimeout::mediumMs()),
                     qPrintable(QStringLiteral("Result is '%1'").arg(hint->property("text").toString())));
            QVERIFY2(QTest::qWaitFor([&] { return calibrate->property("enabled").toBool(); }, TestTimeout::mediumMs()), "Calibrate is not available after the timeout");
            QVERIFY2(orientationRow->property("enabled").toBool(), "The orientation stays locked after the timeout");
            QVERIFY_NO_FAILURE(_sensors().click(QStringLiteral("sensorsCal_largeVehicleCalibrate")));

            mockLink->sendStatusTextMessage(MAV_SEVERITY_INFO, QStringLiteral("Mag quick calibration finished"));

            QVERIFY2(QTest::qWaitFor([&] { return hint->property("text").toString().startsWith(QStringLiteral("Offsets set")); }, TestTimeout::mediumMs()),
                     qPrintable(QStringLiteral("Result is '%1'").arg(hint->property("text").toString())));
            QCOMPARE(clock.pendingCount(), 0);
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("sensorsCal_largeVehicleReboot")), "Reboot not offered after the calibration");

            // Cancel before starting just closes the panel
            QVERIFY_NO_FAILURE(_sensors().click(QStringLiteral("sensorsSetup_closeCalibration")));
            QVERIFY_NO_FAILURE(_sensors().verifyHidden(QStringLiteral("sensorsSetup_startCalibration")));
        });
}
