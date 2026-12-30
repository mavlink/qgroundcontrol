#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtQml/QQmlAbstractUrlInterceptor>

#include "Fixtures/MockVehicleFixture.h"
#include "Fixtures/RAIIFixtures.h"
#include "Items/FlyViewItems.h"
#include "Items/PlanViewItems.h"
#include "QmlItems.h"
#include "UnitTest.h"

class MapPositionTracker;
class MockLink;
class QQmlApplicationEngine;
class QQuickItem;
class QQuickWindow;
class QVariant;
class Vehicle;

/// Base class for QML UI smoke tests.
///
/// Provides engine boot/teardown so individual test classes only contain the logic that is unique to them. Test a
/// component that doesn't need the rest of the UI with QmlComponentTest or QmlVehicleTest instead.
///
/// The base class overrides cleanup() to call stopUI() automatically, so the
/// QML engine and window are always destroyed even when a QVERIFY/QFAIL aborts
/// the test slot early.
///
/// Usage pattern:
/// \code
///   void MyTest::_testSomething()
///   {
///       startUI();
///       // ... test-specific code using _window, _rootItem, clickButton() ...
///       stopUI();   // optional: cleanup() will call it if omitted
///   }
/// \endcode
class QmlUITestBase : public UnitTest, public QmlItems
{
    Q_OBJECT

protected slots:

    void cleanup() override
    {
        _verifyFileDialogTestHookConsumed();
        stopUI();
        _qmlUrlOverrides.clear();
        _resetGeoMapCameraViews();
        _ackTimeout.reset();
        UnitTest::cleanup();
    }

    void cleanupTestCase() override
    {
        _destroyUIEngine();
        UnitTest::cleanupTestCase();
    }

protected:
    /// Adds the items in view to failure dumps.
    QString failureContextSummary() const override;

    /// Boot the full QML UI (MainWindow). Initialises subsystems, suppresses
    /// first-run prompts, registers image providers, and waits for the window
    /// to be exposed. Uses QVERIFY internally — check QTest::currentTestFailed()
    /// on return to propagate failures to the calling test slot.
    void startUI();

    /// Makes the next startUI() load \a replacement wherever the UI loads \a original, so a test can stand in
    /// for a QML file which custom builds override. Such a test gets its own engine. Overrides are cleared after each test.
    void overrideQmlFile(const QUrl& original, const QUrl& replacement);

    /// Sets the map heading the views share, as an earlier run would have left it. Call before startUI().
    void setSavedSharedMapHeading(double heading);

    /// Close and delete the window. The suite's next startUI() creates a new one in the same QML engine, which has
    /// the QML files loaded already.
    /// When a MockLink is active, call mockLink->disconnect() first so the
    /// window tears down with a null vehicle — this intentionally exposes
    /// null-reference bugs in QML bindings.
    void stopUI();

    /// Fail the current test if the QGCFileDialogController test hook is still
    /// armed at teardown. A hook armed but never consumed means the expected
    /// dialog never opened; left armed it would be silently consumed by the
    /// next dialog anywhere — possibly in a later test. Clears the hook so the
    /// failure stays in the offending test.
    void _verifyFileDialogTestHookConsumed();

    /// The views of the main window
    FlyViewItems flyView() const { return FlyViewItems(_rootItem, QStringLiteral("mainView_fly")); }
    PlanViewItems planView() const { return PlanViewItems(_rootItem, QStringLiteral("mainView_plan")); }

    /// Waits for the GeoMap's initial vehicle centering and zoom before a test positions the camera or starts a gesture.
    static MapPositionTracker* waitForMapVehiclePosition(QQuickItem* map);

    /// Resize the main window to \a width, below its minimum if needed, and wait for the UI to follow. Returns false
    /// after recording a test failure.
    bool setWindowWidth(int width);

    /// ScreenTools.narrowViewWidth rounded up: the smallest window width at which Vehicle Configuration shows its
    /// sidebar beside the page. Returns 0 after recording a test failure.
    int narrowViewWidth();

    /// Widen the main window if Vehicle Configuration would hide its sidebar. The offscreen screen is 800 pixels wide,
    /// which is above or below that limit depending on the platform's font.
    bool widenWindowForSidebar();

    /// Open the toolbar Q-logo tool-select dropdown and click the entry with
    /// objectName \a viewObjectName (e.g. "toolbar_viewPlan", "toolbar_viewClose").
    /// Clicks the Q logo, waits up to \a timeoutMs for the entry to appear, then
    /// clicks it. Returns false (after recording a test failure) if any step fails.
    bool clickToolSelectDropdownButton(const QString& viewObjectName, int timeoutMs = TestTimeout::mediumMs());

    /// Open Settings and click the page button titled \a pageName (e.g. "Maps",
    /// "RTK Corrections"), then wait for that page to show. Returns false (after
    /// recording a test failure) if any step fails.
    bool openSettingsPage(const QString& pageName);

    /// Qt Quick 3D requires an RHI-based scene graph backend. Where the test harness forces the software backend (e.g.
    /// macOS offscreen), a View3D such as the Fly View map cannot render, and Qt emits two known warnings for it. This
    /// ignores them there. On RHI backends they fail the test, as they should.
    /// @return false when the backend cannot be determined
    bool ignoreSoftwareBackendWarnings();

    /// Convenience wrapper: boots the UI, connects a MockLink, runs \a body
    /// with the active MockLink and Vehicle, then tears down in the correct
    /// order (disconnect → stopUI).
    ///
    /// \a body may use QVERIFY2/QFAIL; on failure the lambda returns early and
    /// teardown still runs via the scope guard.
    void runWithMockLink(const MockVehicleFixture::Start& factory, const std::function<void(QPointer<MockLink>, Vehicle*)>& body);

    /// Disconnect every MockLink and wait for the active vehicle to clear.
    /// Safe to call without one. Always call before stopUI() so
    /// QML handles a null vehicle while the window is still open, exposing
    /// binding bugs.
    void disconnectMockLink();

    /// Start a MockLink using \a factory, wait for the vehicle to connect and
    /// parameters to be fully loaded, then return the MockLink pointer and set
    /// \a vehicleOut to the active Vehicle.
    ///
    /// Returns null and marks the test failed on any error — check the return
    /// value before proceeding. The caller owns teardown: call
    /// disconnectMockLink(), then stopUI() — disconnecting first forces QML to handle a null vehicle while
    /// the window is still open, exposing binding bugs.
    QPointer<MockLink> connectMockLinkAndWaitReady(const MockVehicleFixture::Start& factory, Vehicle*& vehicleOut);

    QQmlApplicationEngine* _engine = nullptr;
    QQuickWindow* _window = nullptr;
    int _viewDelay = 0;  ///< ms to pause between view switches when onscreen
    int _pageDelay = 0;  ///< ms to pause between page switches when onscreen

private:
    std::optional<TestFixtures::MavCommandAckTimeoutFixture> _ackTimeout;
    QHash<QUrl, QUrl> _qmlUrlOverrides;
    std::unique_ptr<QQmlAbstractUrlInterceptor> _qmlUrlInterceptor;

    /// Creates the engine unless the suite already has one that can be used
    void _createUIEngine();
    void _destroyUIEngine();

    void _resetGeoMapCameraViews();
};
