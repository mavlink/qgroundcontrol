#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtQml/QQmlAbstractUrlInterceptor>

#include "Fixtures/RAIIFixtures.h"
#include "UnitTest.h"

class GeoMapCamera;
class MockLink;
class QQmlApplicationEngine;
class QQuickItem;
class QQuickWindow;
class QVariant;
class Vehicle;

/// Base class for QML UI smoke tests.
///
/// Provides engine boot/teardown and common click helpers so individual test
/// classes only contain the logic that is unique to them.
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
class QmlUITestBase : public UnitTest
{
    Q_OBJECT

public:
    /// Searches the visual tree, including Repeater delegates and hidden items.
    static QQuickItem* findItem(QQuickItem* root, const QString& objectName);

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

    struct FlyViewGeoMap
    {
        QQuickItem* viewport = nullptr;
        QQuickItem* map = nullptr;
        GeoMapCamera* camera = nullptr;
    };

    struct PlanViewGeoMap
    {
        QQuickItem* map = nullptr;
        GeoMapCamera* camera = nullptr;
    };

    /// The GeoMap of the Fly or Plan view once it shows. Fails the test if it doesn't: call QVERIFY_NO_FAILURE().
    FlyViewGeoMap flyViewGeoMap();
    PlanViewGeoMap planViewGeoMap();

    /// Finds a visible QQuickItem by objectName in the visual tree, polling with
    /// 50ms intervals up to timeoutMs. Returns nullptr if not found within the timeout.
    static QQuickItem* findVisibleItem(QQuickItem* root, const QString& objectName, int timeoutMs = TestTimeout::mediumMs());

    /// The virtual joysticks' thumb pads that show under \a root, in tree order.
    static QList<QQuickItem*> virtualJoystickPads(QQuickItem* root);

    /// Whether every Loader that holds \a item has finished. An asynchronous Loader shows its content while bindings
    /// are still being evaluated and before its onLoaded handler has run.
    static bool isItemLoaded(const QQuickItem* item);

    /// Wait until \a item can take mouse input: it is loaded, and its scene position has settled (positioners and
    /// animations may still move an item that has just become visible). clickButton() and clickItemFraction() do this
    /// themselves; call it before a dragMouse() that starts on an item. Fails the test if the item is destroyed.
    bool waitForItemReady(QQuickItem* item, const QString& objectName);

    /// Click the visible QQuickItem with \a objectName in the current window.
    /// Waits for the item's scene position to settle before clicking and fails
    /// the test if the click point lies outside the window. Returns false if
    /// the item cannot be found or cannot be clicked.
    bool clickButton(const QString& objectName);

    /// Click the visible QQuickItem with \a objectName at a fractional position
    /// within the item ((0.5, 0.5) is the center). Returns false if the item
    /// cannot be found.
    bool clickItemFraction(const QString& objectName, qreal fractionX, qreal fractionY);

    /// Find an item that may live in a virtualized view (ListView/TableView/
    /// TreeView) inside the flickable with \a flickableObjectName. Virtualized
    /// delegates only exist near the viewport, so this steps the flickable
    /// through its content range until the item instantiates, then scrolls it
    /// into view. Returns nullptr if the item never appears.
    QQuickItem* findVisibleItemScrolled(const QString& objectName, const QString& flickableObjectName);

    /// Convenience: findVisibleItemScrolled() followed by clickButton().
    bool clickButtonScrolled(const QString& objectName, const QString& flickableObjectName);

    /// The bounds of \a item in window coordinates.
    static QRectF sceneRect(const QQuickItem* item);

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

    /// Drags \a button between two window positions in steps, as a hand does
    void dragMouse(const QPoint& from, const QPoint& to, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier);

    /// Wait up to \a timeoutMs for a QGCPopupDialog whose title contains
    /// \a titleSubstring to become visible. Matches against the dialog title
    /// label (objectName "popupDialog_title"). Returns true once found.
    bool waitForDialog(const QString& titleSubstring, int timeoutMs = TestTimeout::mediumMs());

    /// Returns true if a QGCPopupDialog whose title contains \a titleSubstring
    /// is currently visible. Does not wait — use to assert a dialog is absent.
    bool dialogVisible(const QString& titleSubstring);

    /// Wait up to \a timeoutMs for the popup dialog accept button to become
    /// visible, then click it. Returns false if the button never appears.
    bool acceptDialog(int timeoutMs = TestTimeout::mediumMs());

    /// Wait up to \a timeoutMs for the popup dialog reject button to become
    /// visible, then click it. Returns false if the button never appears.
    bool rejectDialog(int timeoutMs = TestTimeout::mediumMs());

    /// Verify the enabled state of a visible item found by \a objectName,
    /// waiting up to TestTimeout::mediumMs() for bindings to settle. Returns false (after
    /// recording a test failure) if the item is missing or the enabled state
    /// does not match. \a context is prepended to failure messages.
    bool verifyEnabled(const QString& objectName, bool expectedEnabled, const QString& context);

    /// Verify the primary (highlight) state of a button found by \a objectName.
    /// Same semantics as verifyEnabled().
    bool verifyPrimary(const QString& objectName, bool expectedPrimary, const QString& context);

    /// Verify the checked state of a checkable button found by \a objectName.
    /// Same semantics as verifyEnabled().
    bool verifyChecked(const QString& objectName, bool expectedChecked, const QString& context);

    /// Same semantics as verifyEnabled().
    bool verifyText(const QString& objectName, const QString& expectedText, const QString& context);

    /// Verify an arbitrary property of a visible item found by \a objectName,
    /// waiting up to TestTimeout::mediumMs() for bindings to settle. Fails the test if the
    /// item is missing, the property does not exist, or the value never matches.
    bool verifyProperty(const QString& objectName, const char* propertyName, const QVariant& expectedValue, const QString& context);

    /// Verify that an item found by \a objectName is present-and-visible
    /// (\a expectedVisible true) or absent/hidden (false), waiting up to
    /// TestTimeout::mediumMs(). Fails the test on mismatch.
    bool verifyVisibility(const QString& objectName, bool expectedVisible, const QString& context);

    /// Qt Quick 3D requires an RHI-based scene graph backend. Where the test
    /// harness forces the software backend (e.g. macOS offscreen), View3D cannot
    /// render — scene objects still instantiate — and Qt emits two known warnings
    /// when a frame renders a View3D. When the live window's backend is not
    /// RHI-based, registers log expectations for those warnings so strict-mode
    /// log checking passes. With \a strict true the warnings MUST occur (caller
    /// must call verifyExpectedLogMessage() twice after showing the 3D view —
    /// catches Qt behavior changes); with \a strict false 0..N occurrences are
    /// tolerated. startUI() makes the non-strict call for every test, because the
    /// Fly View map is a View3D. Its warnings also satisfy a strict call, which
    /// therefore no longer proves that a later View3D emitted them.
    /// On RHI backends nothing is registered, so the warnings would fail the
    /// test — as they should. Returns whether the backend is RHI-based, or
    /// std::nullopt when it cannot be determined (caller must fail the test).
    /// Call after startUI().
    std::optional<bool> expectSoftwareBackendWarnings(bool strict = true);

    /// Scroll the QQuickFlickable identified by \a flickableObjectName so that
    /// \a item's centre is fully visible inside the flickable. Fails the test
    /// and returns false if the item never settles inside the flickable's
    /// clickable region; returns false without failing if \a item is null or
    /// the flickable cannot be found.
    bool scrollIntoView(QQuickItem* item, const QString& flickableObjectName);

    /// Shared click implementation: waits until the item is ready, verifies the
    /// click point is inside the window, then clicks. Fails the test
    /// and returns false if the point never lands inside the window.
    bool _clickItemAt(QQuickItem* item, qreal fractionX, qreal fractionY, const QString& objectName);

    /// Convenience wrapper: boots the UI, connects a MockLink, runs \a body
    /// with the active MockLink and Vehicle, then tears down in the correct
    /// order (disconnect → stopUI).
    ///
    /// \a body may use QVERIFY2/QFAIL; on failure the lambda returns early and
    /// teardown still runs via the scope guard.
    void runWithMockLink(const std::function<MockLink*()>& factory, const std::function<void(QPointer<MockLink>, Vehicle*)>& body);

    /// Disconnect a MockLink and wait for the active vehicle to clear.
    /// Safe to call with a null pointer. Always call before stopUI() so
    /// QML handles a null vehicle while the window is still open, exposing
    /// binding bugs.
    void disconnectMockLink(QPointer<MockLink> mockLink);

    /// Start a MockLink using \a factory, wait for the vehicle to connect and
    /// parameters to be fully loaded, then return the MockLink pointer and set
    /// \a vehicleOut to the active Vehicle.
    ///
    /// Returns null and marks the test failed on any error — check the return
    /// value before proceeding. The caller owns teardown: call
    /// disconnectMockLink(), then stopUI() — disconnecting first forces QML to handle a null vehicle while
    /// the window is still open, exposing binding bugs.
    QPointer<MockLink> connectMockLinkAndWaitReady(const std::function<MockLink*()>& factory, Vehicle*& vehicleOut);

    QQmlApplicationEngine* _engine = nullptr;
    QQuickWindow* _window = nullptr;
    QQuickItem* _rootItem = nullptr;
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

    /// Saves a picture of the window under the temporary directory, which CI uploads with the test results
    void _saveFailureScreenshot();

    /// Shared implementation for the verify* helpers: find the visible item,
    /// guard against the property not existing (an invalid QVariant silently
    /// converts to false/"" which would make false/empty expectations pass
    /// vacuously), then wait up to TestTimeout::mediumMs() for the property to match.
    /// Exposed publicly as verifyProperty().
    bool _verifyItemProperty(const QString& objectName, const char* propertyName, const QVariant& expectedValue, const QString& context);
};
