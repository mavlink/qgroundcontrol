#include "APMSensorsCalibrationUITest.h"

#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "GPSManager.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "PositionManager.h"
#include "Support/GPSTestHelpers.h"
#include "Vehicle.h"

UT_REGISTER_TEST(APMSensorsCalibrationUITest)

void APMSensorsCalibrationUITest::init()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    VehicleConfigUITestBase::init();
}

// ---------------------------------------------------------------------------
// _testCompassCalibration
// ---------------------------------------------------------------------------
void APMSensorsCalibrationUITest::_testCompassCalibration()
{
    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(resetAPMParamsToUncalibrated(vehicle));

                        QVERIFY_NO_FAILURE(navigateToAPMSensorsPage());

                        // Both indicators must be orange (not calibrated)
                        QVERIFY_NO_FAILURE(verifyAPMCalIndicators(/*compassGreen=*/false, /*accelGreen=*/false, "after param reset"));

                        // -------------------------------------------------------------------
                        // 1. Accel calibration (required before compass on APM)
                        // -------------------------------------------------------------------
                        QVERIFY_NO_FAILURE(runAPMFullAccelCal());

                        QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

                        // Accel indicator should now be green; compass still orange
                        QVERIFY_NO_FAILURE(verifyAPMCalIndicators(/*compassGreen=*/false, /*accelGreen=*/true, "after accel cal"));

                        // -------------------------------------------------------------------
                        // 2. Compass calibration
                        // -------------------------------------------------------------------
                        QVERIFY_NO_FAILURE(runAPMCompassCal());

                        QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

                        // Both indicators must be green
                        verifyAPMCalIndicators(/*compassGreen=*/true, /*accelGreen=*/true, "after compass cal");
                    });
}

// ---------------------------------------------------------------------------
// _testCompassCalibrationCancel
// ---------------------------------------------------------------------------
void APMSensorsCalibrationUITest::_testCompassCalibrationCancel()
{
    runWithMockLink(
        [] { return MockLink::startAPMArduCopterMockLink(); },
        [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
            QVERIFY_NO_FAILURE(resetAPMParamsToUncalibrated(vehicle));

            QVERIFY_NO_FAILURE(navigateToAPMSensorsPage());

            // Must do accel first
            QVERIFY_NO_FAILURE(runAPMFullAccelCal());
            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

            // Start compass cal
            QVERIFY2(clickButton(QStringLiteral("sensorsSetup_calibrateCompass")), "Failed to click Compass button");
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton")), "Pre-compass-cal dialog not found");
            QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to accept pre-compass-cal dialog");

            // Wait for some progress
            QQuickItem* progressBar = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_progressBar"));
            QVERIFY2(progressBar, "Progress bar not found");
            QVERIFY2(QTest::qWaitFor([&] { return progressBar->property("value").toDouble() > 0.0; }, TestTimeout::mediumMs()), "Compass cal progress never started");

            // Cancel
            QVERIFY2(clickButton(QStringLiteral("sensorsSetup_cancelButton")), "Failed to click Cancel button");

            // After cancel the cancel button should become disabled (cal no longer active)
            QQuickItem* cancelBtn = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_cancelButton"));
            QVERIFY2(cancelBtn, "Cancel button not found after cancel");
            QVERIFY2(QTest::qWaitFor([&] { return !cancelBtn->property("enabled").toBool(); }, TestTimeout::mediumMs()), "Cancel button still enabled after cancellation");

            // Cancelling restores COMPASS_CAL_FIT and refreshes the calibration params; both must finish before teardown
            ParameterManager* mgr = vehicle->parameterManager();
            QVERIFY_TRUE_WAIT(!mgr->pendingWrites(), TestTimeout::mediumMs());
            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

            // COMPASS_OFS_X must still be 0 (compass not calibrated)
            QVERIFY2(mgr->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("COMPASS_OFS_X")), "COMPASS_OFS_X parameter not found");
            Fact* compassOfs = mgr->getParameter(ParameterManager::defaultComponentId, QStringLiteral("COMPASS_OFS_X"));
            QVERIFY2(qFuzzyIsNull(compassOfs->rawValue().toFloat()), "COMPASS_OFS_X is non-zero after compass cal cancel");

            // Compass indicator still orange
            verifyAPMCalIndicators(/*compassGreen=*/false, /*accelGreen=*/true, "after compass cal cancel");
        });
}

// ---------------------------------------------------------------------------
// _testCompassCalibrationIgnoresStaleFailedReports
//
// ArduPilot keeps streaming MAG_CAL_REPORT(MAG_CAL_FAILED) after a failed
// onboard compass cal until it is cancelled. Starting a new calibration while
// that stream is active must not instantly complete/fail the new cal.
// ---------------------------------------------------------------------------
void APMSensorsCalibrationUITest::_testCompassCalibrationIgnoresStaleFailedReports()
{
    runWithMockLink(
        [] { return MockLink::startAPMArduCopterMockLink(); },
        [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
            QVERIFY_NO_FAILURE(resetAPMParamsToUncalibrated(vehicle));

            QVERIFY_NO_FAILURE(navigateToAPMSensorsPage());

            // Must do accel first
            QVERIFY_NO_FAILURE(runAPMFullAccelCal());
            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

            // Simulate leftover MAG_CAL_REPORT(FAILED) stream from a previously failed cal
            mockLink->startAPMStaleFailedMagCalReportStreaming();

            // Start compass cal while the stale stream is active
            QVERIFY2(clickButton(QStringLiteral("sensorsSetup_calibrateCompass")), "Failed to click Compass button");
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton")), "Pre-compass-cal dialog not found");
            QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to accept pre-compass-cal dialog");

            // The stale failed reports must not terminate the new calibration: the cancel
            // button stays enabled while a compass cal is active, so it must remain enabled.
            QQuickItem* cancelBtn = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_cancelButton"));
            QVERIFY2(cancelBtn, "Cancel button not found");
            QVERIFY2(QTest::qWaitFor([&] { return cancelBtn->property("enabled").toBool(); }, TestTimeout::mediumMs()), "Compass cal never became active");

            // Starting the new cal must have cancelled the stale stream on the vehicle
            QVERIFY2(QTest::qWaitFor([&] { return !mockLink->apmStaleFailedMagCalReportStreamingActive(); }, TestTimeout::mediumMs()),
                     "Stale failed MAG_CAL_REPORT stream was never cancelled");

            // Calibration must still be running (not instantly completed/failed by a stale report). With the
            // stream cancelled, any report still in flight is processed within a few event-loop turns.
            QVERIFY2(!QTest::qWaitFor([&] { return !cancelBtn->property("enabled").toBool(); }, 500), "Compass cal terminated prematurely - stale MAG_CAL_REPORT was processed");

            // Now let the normal MockLink progress simulation complete the calibration
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton"), TestTimeout::longMs()), "Post-compass-cal dialog not shown");
            QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to dismiss post-compass-cal dialog");

            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

            // Both indicators must be green - the cal completed successfully
            verifyAPMCalIndicators(/*compassGreen=*/true, /*accelGreen=*/true, "after compass cal with stale reports");
        });
}

// ---------------------------------------------------------------------------
// _testCompassCalibrationStartRejected
//
// MAG_CAL_PROGRESS/REPORT are ignored until MAV_CMD_DO_START_MAG_CAL is
// accepted, so a rejected START is the only exit path for a cal that never
// starts. Verify the UI exits cleanly instead of staying in a running state.
// ---------------------------------------------------------------------------
void APMSensorsCalibrationUITest::_testCompassCalibrationStartRejected()
{
    runWithMockLink(
        [] { return MockLink::startAPMArduCopterMockLink(); },
        [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
            QVERIFY_NO_FAILURE(resetAPMParamsToUncalibrated(vehicle));

            QVERIFY_NO_FAILURE(navigateToAPMSensorsPage());

            // Must do accel first
            QVERIFY_NO_FAILURE(runAPMFullAccelCal());
            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

            // Vehicle rejects MAV_CMD_DO_START_MAG_CAL
            mockLink->setAPMMagCalStartFailureMode(true);

            // START is sent with showError=true so the rejection first shows the command
            // error, then _stopCalibration(StopCalibrationFailed) shows the cal failed message.
            expectAppMessage(QRegularExpression(QStringLiteral("command failed")));
            expectAppMessage(QRegularExpression(QStringLiteral("Calibration failed")));

            QVERIFY2(clickButton(QStringLiteral("sensorsSetup_calibrateCompass")), "Failed to click Compass button");
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton")), "Pre-compass-cal dialog not found");
            QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to accept pre-compass-cal dialog");

            // The rejected START must cleanly stop the calibration: the cancel button is only
            // enabled while a cal is active, so it must end up disabled.
            QQuickItem* cancelBtn = findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_cancelButton"));
            QVERIFY2(cancelBtn, "Cancel button not found");
            QVERIFY2(QTest::qWaitFor([&] { return !cancelBtn->property("enabled").toBool(); }, TestTimeout::longMs()), "Compass cal still active after START was rejected");

            verifyExpectedLogMessage();  // command failed
            verifyExpectedLogMessage();  // Calibration failed

            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

            // Compass indicator still orange, accel green
            verifyAPMCalIndicators(/*compassGreen=*/false, /*accelGreen=*/true, "after rejected compass cal start");
        });
}

// ---------------------------------------------------------------------------
// _testFastCompassCalibrationPosition
//
// The vehicle looks up the magnetic field at the position it is sent, or at its own for 0, 0.
// ---------------------------------------------------------------------------
void APMSensorsCalibrationUITest::_testFastCompassCalibrationPosition_data()
{
    QTest::addColumn<bool>("vehicleHasPosition");
    QTest::newRow("vehicle-position") << true;
    // MockLink's submarine reports no position.
    QTest::newRow("gcs-position") << false;
}

void APMSensorsCalibrationUITest::_testFastCompassCalibrationPosition()
{
    QFETCH(const bool, vehicleHasPosition);
    const QGeoCoordinate gcsPosition(-33.5, 151.25);

    runWithMockLink([vehicleHasPosition] { return vehicleHasPosition ? MockLink::startAPMArduCopterMockLink() : MockLink::startAPMArduSubMockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        GPSTest::PositionSource source;
                        const GPSTest::ScopedPositionSource binding(*GPSManager::instance()->positionManager(), source);
                        QGeoPositionInfo fix(gcsPosition, QDateTime::currentDateTimeUtc());
                        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 3);
                        source.publish(fix);
                        QTRY_COMPARE_WITH_TIMEOUT(vehicle->coordinate().isValid(), vehicleHasPosition, TestTimeout::mediumMs());

                        QVERIFY_NO_FAILURE(navigateToAPMSensorsPage());
                        QVERIFY(clickButton(QStringLiteral("sensorsSetup_calibrateCompass")));
                        QVERIFY(clickButtonScrolled(QStringLiteral("sensorsSetup_fastCompassCalibration"), QStringLiteral("popupDialog_flickable")));
                        QCOMPARE(findVisibleItem(_rootItem, QStringLiteral("sensorsSetup_useGcsPosition"), 0) != nullptr, !vehicleHasPosition);
                        if (!vehicleHasPosition) {
                            // Without the ground station's position, the calibration waits for one.
                            source.fail(QGeoPositionInfoSource::ClosedError);
                            QVERIFY(verifyEnabled(QStringLiteral("popupDialog_acceptButton"), false, QStringLiteral("without a position")));
                            fix.setTimestamp(QDateTime::currentDateTimeUtc());
                            source.publish(fix);
                            QVERIFY(verifyEnabled(QStringLiteral("popupDialog_acceptButton"), true, QStringLiteral("with a position")));
                        }
                        QVERIFY(clickButton(QStringLiteral("popupDialog_acceptButton")));

                        QVERIFY_TRUE_WAIT(mockLink->receivedMavCommandCount(MAV_CMD_FIXED_MAG_CAL_YAW) == 1, TestTimeout::mediumMs());
                        mavlink_message_t message{};
                        QVERIFY(mockLink->lastReceivedMavCommand(MAV_CMD_FIXED_MAG_CAL_YAW, message));
                        mavlink_command_long_t command{};
                        mavlink_msg_command_long_decode(&message, &command);
                        QCOMPARE(command.param3, vehicleHasPosition ? 0.f : static_cast<float>(gcsPosition.latitude()));
                        QCOMPARE(command.param4, vehicleHasPosition ? 0.f : static_cast<float>(gcsPosition.longitude()));
                        QVERIFY(clickButton(QStringLiteral("popupDialog_acceptButton")));
                    });
}

// ---------------------------------------------------------------------------
// _testAccelCalibration
// ---------------------------------------------------------------------------
void APMSensorsCalibrationUITest::_testAccelCalibration()
{
    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(resetAPMParamsToUncalibrated(vehicle));

                        QVERIFY_NO_FAILURE(navigateToAPMSensorsPage());

                        QVERIFY_NO_FAILURE(verifyAPMCalIndicators(/*compassGreen=*/false, /*accelGreen=*/false, "after param reset"));

                        QVERIFY_NO_FAILURE(runAPMFullAccelCal());

                        QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));

                        // INS_ACCOFFS_X must be non-zero (MockLink writes 0.1 on SUCCESS)
                        ParameterManager* mgr = vehicle->parameterManager();
                        QVERIFY2(mgr->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("INS_ACCOFFS_X")), "INS_ACCOFFS_X parameter not found");
                        Fact* accelOfs = mgr->getParameter(ParameterManager::defaultComponentId, QStringLiteral("INS_ACCOFFS_X"));
                        QVERIFY2(QTest::qWaitFor([&] { return !qFuzzyIsNull(accelOfs->rawValue().toFloat()); }, TestTimeout::longMs()),
                                 "INS_ACCOFFS_X still 0 after accel cal — param refresh did not bring back non-zero value");

                        // Accel indicator green, compass still orange
                        verifyAPMCalIndicators(/*compassGreen=*/false, /*accelGreen=*/true, "after accel cal");
                    });
}
