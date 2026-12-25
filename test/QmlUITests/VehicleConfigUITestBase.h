#pragma once

#include "QmlUITestBase.h"

class QQuickItem;
class Vehicle;

/// Base class for UI tests which exercise the vehicle Configure view.
///
/// Adds the navigation and parameter-reset helpers shared by the vehicle
/// config tests on top of QmlUITestBase. All helpers use QVERIFY internally —
/// wrap calls in QVERIFY_NO_FAILURE() to propagate failures to the
/// calling test slot.
class VehicleConfigUITestBase : public QmlUITestBase
{
    Q_OBJECT

protected:
    /// objectName of an item with a text property on the Sensors page, whose text is a QML qsTr string so it
    /// retranslates when the language changes. Used by clickThroughAllComponentsAllLocales() to verify the switch.
    virtual QString languageAnchorObjectName() const;

    /// Navigate from the Fly view to the Configure view and wait for
    /// vehicleConfig_root to appear, in a window wide enough to show the sidebar.
    void navigateToConfigureView();

    /// Click the vehicle config sidebar button with \a objectName (component or
    /// section): scrolls it into view, clicks its centre and waits for the page
    /// switch. Returns the button item, or null after recording a test failure
    /// if it cannot be found.
    QQuickItem* clickSidebarButton(const QString& objectName);

    /// navigateToConfigureView() followed by clickSidebarButton(). Returns null after recording a test failure.
    QQuickItem* openComponentPage(const QString& buttonObjectName);

    /// Reset the MockLink parameters to the firmware defaults from the parameter
    /// metadata and refresh them so the test starts from a known state.
    /// \a sentinelParamName must be a parameter that is non-default in
    /// PX4MockLink.params and defaults to 0 in the metadata: it acts as the
    /// sentinel for the refresh completing.
    void resetParamsToFirmwareDefaults(Vehicle* vehicle, const QString& sentinelParamName);

    /// Reset an APM MockLink to an uncalibrated state by sending
    /// MAV_CMD_PREFLIGHT_STORAGE param1=2 (which MockLink now zeros the
    /// calibration-indicator params for ArduPilot) and waiting for
    /// COMPASS_OFS_X to read back as 0 from the vehicle.
    void resetAPMParamsToUncalibrated(Vehicle* vehicle);

    /// Click through every vehicle component in the config sidebar and verify
    /// each one loads a panel. Hidden components (e.g. optional peripherals not
    /// present) are skipped silently. When non-empty, \a vehicleName is
    /// prepended to failure messages.
    void clickThroughAllComponents(Vehicle* vehicle, const QString& vehicleName = QString());

    /// Run clickThroughAllComponents() in English and then again with the
    /// Chinese translations loaded. Guards against section filtering that
    /// compares translated strings rendering blank pages (issue #14929).
    void clickThroughAllComponentsAllLocales(Vehicle* vehicle, const QString& vehicleName = QString());

    /// Verify the currently loaded config panel actually renders visible
    /// content (at least one visible text/control/image item), not just that
    /// the loader has an item. Catches blank-page regressions.
    void verifyPanelContentVisible(const QString& context);

    /// Wait for _refreshParams() traffic to settle so link teardown doesn't cut
    /// off in-flight PARAM_REQUEST_READs (which can log warnings that fail
    /// strict mode). Fails the test if traffic is still active after 10s;
    /// callers must use QVERIFY_NO_FAILURE().
    void waitForParamRefreshQuiet(Vehicle* vehicle);

    /// Counts the items in the window whose objectName starts with \a prefix, leaving out the names in \a excluded.
    /// Returns {visible, total}, for checking a filtered page's row count.
    QPair<int, int> countRows(const QString& prefix, const QStringList& excluded = {}) const;

    /// Navigate from the Fly view to the APM Sensors page and wait for the
    /// calibration indicator buttons to appear.
    void navigateToAPMSensorsPage();

    /// Verify the two APM Sensors calibration indicator buttons reflect the
    /// expected green/orange state.
    void verifyAPMCalIndicators(bool compassGreen, bool accelGreen, const char* context);

    /// Run a complete full accelerometer calibration from the APM Sensors page
    /// by clicking Next for each of the six poses as MockLink drives the
    /// ACCELCAL_VEHICLE_POS handshake, then dismiss the post-cal dialog.
    void runAPMFullAccelCal();

    /// Run a complete onboard compass calibration from the APM Sensors page as
    /// MockLink drives the MAG_CAL_PROGRESS/MAG_CAL_REPORT protocol, then
    /// dismiss the compass results dialog. Accel cal must already be complete.
    void runAPMCompassCal();
};
