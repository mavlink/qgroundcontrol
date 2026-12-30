#pragma once

#include "Items/PX4SensorsItems.h"
#include "VehicleConfigUITestBase.h"

class QString;
class Vehicle;

/// UI test that boots the full QML UI with a PX4 MockLink vehicle connected,
/// navigates to the Sensors setup page and runs complete magnetometer and
/// accelerometer calibrations by clicking the real UI buttons.
/// MockLinkPX4Calibration simulates the PX4 firmware [cal] protocol; the test
/// drives it by placing the simulated vehicle into each pose and verifies that
/// the pose indicator images and the progress bar update correctly.
class PX4SensorsCalibrationUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

public:
    PX4SensorsCalibrationUITest() = default;

private slots:
    void _testOrientationCalibration_data();
    void _testOrientationCalibration();
    void _testOrientationCalibrationCancel_data();
    void _testOrientationCalibrationCancel();
    void _testInlineCalibration_data();
    void _testInlineCalibration();
    void _testInlineCalibrationCancel();
    void _testPageTabs();
    void _testOrientationCalibrationFailure_data();
    void _testOrientationCalibrationFailure();
    void _testLargeVehicleCalibration();

private:
    /// Reset the vehicle's parameters, open the Sensors page and check every sensor needs calibration.
    void _openSensorsPage(Vehicle* vehicle);

    /// Navigate from the Fly view to the Sensors page of the Configure view.
    void _navigateToSensorsPanel();

    /// Verify that of the Compass, Gyroscope and Accelerometer rows only \a calibratedRow, if any, shows calibrated,
    /// which leaves the top-level Sensors component button incomplete.
    void _verifyCalibrated(const QString& calibratedRow);

    /// The rows of the tests that run with both of the calibrations that visit each side of the vehicle
    static void _addOrientationButtons();

    /// Starts the calibration of \a button and waits until its first side is under way
    void _startFirstSide(MockLink& mockLink, const QString& button);

    PX4SensorsItems _sensors() const { return PX4SensorsItems(_rootItem, QStringLiteral("mainView_toolDrawer")); }
};
