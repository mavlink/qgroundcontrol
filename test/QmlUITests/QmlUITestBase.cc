#include "QmlUITestBase.h"

#include <functional>

#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QVariant>
#include <QtCore/QtMath>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQml/QQmlIncubationController>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGRendererInterface>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "ColoredSvgImageProvider.h"
#include "Fact.h"
#include "FlyViewSettings.h"
#include "GeometryImage.h"
#include "MAVLinkProtocol.h"
#include "MapPositionTracker.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "PlanViewSettings.h"
#include "QGCApplication.h"
#include "QGCCorePlugin.h"
#include "QGCFileDialogController.h"
#include "QGCImageProvider.h"
#include "QGroundControlQmlGlobal.h"
#include "SettingsManager.h"
#include "TestEnvironment.h"
#include "Vehicle.h"

namespace {

class QmlFileOverrideInterceptor : public QQmlAbstractUrlInterceptor
{
public:
    explicit QmlFileOverrideInterceptor(QHash<QUrl, QUrl> overrides)
        : _overrides(std::move(overrides))
    {}

    QUrl intercept(const QUrl& url, DataType type) override
    {
        if (type != QmlFile) {
            return url;
        }
        return _overrides.value(url, url);
    }

private:
    const QHash<QUrl, QUrl> _overrides;
};

}  // namespace

void QmlUITestBase::overrideQmlFile(const QUrl& original, const QUrl& replacement)
{
    _qmlUrlOverrides.insert(original, replacement);
}

void QmlUITestBase::setSavedSharedMapHeading(double heading)
{
    // The saved heading is loaded when the UI starts, and is also cached in memory
    QSettings settings;
    settings.beginGroup(QStringLiteral("FlightMapPosition"));
    settings.setValue(QStringLiteral("FlightMapHeading"), heading);
    QGroundControlQmlGlobal::setFlightMapHeadingForTest(heading);
}

void QmlUITestBase::_resetGeoMapCameraViews()
{
    // The GeoMap engine maps save these as their cameras move, and they outlive a test function
    FlyViewSettings* const flyViewSettings = SettingsManager::instance()->flyViewSettings();
    PlanViewSettings* const planViewSettings = SettingsManager::instance()->planViewSettings();
    for (Fact* const fact :
         {flyViewSettings->geoMapCameraMode(), flyViewSettings->geoMapCameraTilt(), planViewSettings->geoMapCameraMode(), planViewSettings->geoMapCameraTilt()}) {
        fact->setRawValue(fact->rawDefaultValue());
    }
    QSettings settings;
    settings.beginGroup(QStringLiteral("FlightMapPosition"));
    settings.remove(QStringLiteral("FlightMapHeading"));
    QGroundControlQmlGlobal::setFlightMapHeadingForTest(0.0);
}

void QmlUITestBase::startUI()
{
    // Initialise subsystems needed for the full QML UI
    // Loading and first showing the views blocks the event loop, which on a slow host outlasts the usual ack timeout
    _ackTimeout.emplace(TestTimeout::mediumMs());

    QGCCorePlugin::instance()->init();
    MAVLinkProtocol::instance()->init();
    MultiVehicleManager::instance()->init();

    // Suppress first-run prompts so they don't block the UI
    AppSettings* appSettings = SettingsManager::instance()->appSettings();
    const QList<int> promptIds = QGCCorePlugin::instance()->firstRunPromptStdIds();
    for (int id : promptIds) {
        appSettings->firstRunPromptIdsMarkIdAsShown(id);
    }

    QVERIFY2(QGCCorePlugin::instance(), "Core plugin not available");
    // Custom builds may default advanced UI off; these tests exercise the full UI.
    QGCCorePlugin::instance()->setProperty("showAdvancedUI", true);
    QVERIFY2(QGCCorePlugin::instance()->showAdvancedUI(), "Test requires Advanced UI mode");

    // Ignore benign Qt platform warnings that cannot be avoided in offscreen mode
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("This plugin does not support propagateSizeHints")));
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("QRhiGles2")));
#ifdef Q_OS_MACOS
    // Qt probes Metal even when the window uses the software renderer.
    if (!TestEnvironment::hasMetalDevice()) {
        ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("^No MTLDevice$")));
    }
#endif
    // Async QML incubation rides QQuickWindow's render-loop controller, which never pumps in
    // offscreen mode, so a component still incubating at engine teardown logs this.
    ignoreLogMessage("default", QtInfoMsg, QRegularExpression(QStringLiteral("Object or context destroyed during incubation")));
    // The offscreen incubation drain in stopUI is best-effort.
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("in the process of being created at engine destruction")));

#ifdef QT_DEBUG
    // Debug builds on macOS are ad-hoc signed with an unbound Info.plist, so
    // macOS never shows the camera permission dialog and silently denies access.
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("Access to camera not granted")));
#endif

    QVERIFY_NO_FAILURE(_createUIEngine());

    _engine->load(QUrl(QStringLiteral("qrc:/qml/QGroundControl/MainWindow.qml")));
    QCOMPARE(_engine->rootObjects().size(), 1);

    // Register the engine with the app so showAppMessage() reaches this MainWindow
    // and app message dialogs are shown for real during UI tests.
    qgcApp()->setQmlAppEngine(_engine);

    _window = qobject_cast<QQuickWindow*>(_engine->rootObjects().first());
    QVERIFY(_window);

    QVERIFY(QTest::qWaitForWindowExposed(_window));
    QVERIFY2(ignoreSoftwareBackendWarnings(), "No renderer interface on the main window");

    _viewDelay = (qApp->platformName() != QLatin1String("offscreen")) ? 700 : 0;
    _pageDelay = (qApp->platformName() != QLatin1String("offscreen")) ? 400 : 0;

    _rootItem = _window->contentItem();
}

void QmlUITestBase::_createUIEngine()
{
    if (!_qmlUrlOverrides.isEmpty()) {
        _destroyUIEngine();  // It has already loaded the files that are overridden
    }
    if (_engine) {
        return;
    }

    _engine = QGCCorePlugin::instance()->createQmlApplicationEngine(this);
    QVERIFY(_engine);

    if (!_qmlUrlOverrides.isEmpty()) {
        _qmlUrlInterceptor = std::make_unique<QmlFileOverrideInterceptor>(_qmlUrlOverrides);
        _engine->addUrlInterceptor(_qmlUrlInterceptor.get());
    }

    _engine->addImageProvider(QStringLiteral("QGCImages"), new QGCImageProvider());
    _engine->addImageProvider(QLatin1String(ColoredSvgImageProvider::ProviderId), new ColoredSvgImageProvider());
    _engine->addImageProvider(QLatin1String(GeometryImage::VehicleGeometryImageProvider::ProviderId), GeometryImage::VehicleGeometryImageProvider::instance());
}

void QmlUITestBase::stopUI()
{
    if (_window) {
        if (QTest::currentTestFailed()) {
            // cleanup() comes too late for these
            saveFailureScreenshot(objectName());
            dumpFailureContextIfTestFailed(QStringLiteral("before the window closes"));
        }
        if (!_window->close()) {
            // MainWindow vetoed the close to prompt about unsaved work; the prompt is irrelevant to teardown
            _window->hide();
        }
        (void) QTest::qWaitFor([this] { return !_window->isVisible(); }, TestTimeout::shortMs());
        // Deliver close handlers and their deferred deletes while the window and engine are still alive.
        settleEventLoopForCleanup();

        // Async incubation rides QQuickWindow's render-loop controller, which never
        // pumps in offscreen mode, so pending incubators stall mid-creation and the
        // engine warns "items still being created at engine destruction". Pump the
        // controller directly until it drains so teardown is clean.
        if (QQmlIncubationController* controller = _engine->incubationController()) {
            QElapsedTimer drainTimer;
            drainTimer.start();
            while ((controller->incubatingObjectCount() > 0) && (drainTimer.elapsed() < 2000)) {
                controller->incubateFor(50);
                QCoreApplication::processEvents();
            }
        }

        // Deleting the window while the engine is alive cancels a Loader that is stuck mid-incubation
        delete _window;
    }
    _window = nullptr;
    _rootItem = nullptr;
    qgcApp()->setQmlAppEngine(nullptr);

    if (_qmlUrlInterceptor) {
        _destroyUIEngine();  // Later tests load the original files
    } else if (_engine) {
        // The next window gets new QML singletons
        _engine->clearSingletons();
        _engine->collectGarbage();
    }
    QCoreApplication::processEvents();
}

void QmlUITestBase::_destroyUIEngine()
{
    if (!_engine) {
        return;
    }

    // Release bindings to C++ singletons before engine destruction so they cannot fire during application teardown.
    _engine->collectGarbage();
    settleEventLoopForCleanup();
    _engine->clearComponentCache();
    QCoreApplication::processEvents();

    if (_qmlUrlInterceptor) {
        _engine->removeUrlInterceptor(_qmlUrlInterceptor.get());
    }
    QGCCorePlugin::instance()->destroyQmlApplicationEngine(_engine);
    _qmlUrlInterceptor.reset();
    _engine = nullptr;
    QCoreApplication::processEvents();
}

QString QmlUITestBase::failureContextSummary() const
{
    return UnitTest::failureContextSummary() + QStringLiteral("\nItems in view: %1").arg(itemsInView());
}

void QmlUITestBase::_verifyFileDialogTestHookConsumed()
{
    if (QGCFileDialogController::testHookArmed()) {
        QGCFileDialogController::takeTestNextFile();  // clear so later tests aren't contaminated
        QTest::qFail("file dialog test hook was armed but never consumed by a dialog", __FILE__, __LINE__);
    }
}

MapPositionTracker* QmlUITestBase::waitForMapVehiclePosition(QQuickItem* map)
{
    auto* const tracker = map->findChild<MapPositionTracker*>();
    // A mission download can set the first-position flag before the vehicle reports a coordinate.
    const auto hasPosition = [tracker] { return tracker->firstVehiclePositionReceived() && tracker->vehicleCoordinate().isValid(); };
    if (!tracker || !waitForCondition(hasPosition, TestTimeout::longMs(), QStringLiteral("first vehicle position on the map"))) {
        return nullptr;
    }
    return tracker;
}

bool QmlUITestBase::setWindowWidth(int width)
{
    // MainWindowSavedState sets a minimum size that onscreen platforms enforce
    _window->setMinimumWidth(0);
    _window->resize(width, _window->height());
    if (!QTest::qWaitFor([this, width] { return qRound(_rootItem->width()) == width; }, TestTimeout::shortMs())) {
        QTest::qFail(qPrintable(QStringLiteral("Window width is %1 instead of %2").arg(_rootItem->width()).arg(width)), __FILE__, __LINE__);
        return false;
    }
    return true;
}

int QmlUITestBase::narrowViewWidth()
{
    QQmlExpression expression(qmlContext(_window), _window, QStringLiteral("ScreenTools.narrowViewWidth"));
    const int width = qCeil(expression.evaluate().toReal());
    if (width <= 0) {
        QTest::qFail(qPrintable(QStringLiteral("No ScreenTools.narrowViewWidth: %1").arg(expression.error().toString())), __FILE__, __LINE__);
        return 0;
    }
    return width;
}

bool QmlUITestBase::widenWindowForSidebar()
{
    const int width = narrowViewWidth();
    return (width > 0) && ((_window->width() >= width) || setWindowWidth(width));
}

bool QmlUITestBase::clickToolSelectDropdownButton(const QString& viewObjectName, int timeoutMs)
{
    if (!clickButton(QStringLiteral("toolbar_qgcLogo"))) {
        QTest::qFail("Failed to click Q logo button", __FILE__, __LINE__);
        return false;
    }
    if (!findVisibleItem(_rootItem, viewObjectName, timeoutMs)) {
        QTest::qFail(qPrintable(QStringLiteral("Tool select dropdown button not found: %1").arg(viewObjectName)), __FILE__, __LINE__);
        return false;
    }
    if (!clickButton(viewObjectName)) {
        QTest::qFail(qPrintable(QStringLiteral("Failed to click tool select dropdown button: %1").arg(viewObjectName)), __FILE__, __LINE__);
        return false;
    }
    return true;
}

bool QmlUITestBase::openSettingsPage(const QString& pageName)
{
    if (!clickToolSelectDropdownButton(QStringLiteral("toolbar_viewSettings"))) {
        return false;
    }
    const QString buttonName = QStringLiteral("settingsButton_") + pageName;
    QQuickItem* const button = findVisibleItem(_rootItem, buttonName);
    if (!button) {
        QTest::qFail(qPrintable(QStringLiteral("Settings page button not found: %1").arg(buttonName)), __FILE__, __LINE__);
        return false;
    }
    // scrollIntoView fails the test itself when the item never settles into view; the silent
    // false (the flickable is missing) gets its own failure so the click cannot land elsewhere
    if (!scrollIntoView(button, QStringLiteral("settings_buttonList"))) {
        if (!QTest::currentTestFailed()) {
            QTest::qFail(qPrintable(QStringLiteral("Settings page list not found to scroll %1 into view").arg(buttonName)), __FILE__, __LINE__);
        }
        return false;
    }
    if (!_clickItemAt(button, 0.5, 0.5, buttonName)) {
        return false;
    }
    QTest::qWait(_pageDelay);
    // Page root objectNames are sanitized to [A-Za-z0-9_]
    QString wrapperName = QStringLiteral("settingsPage_") + pageName;
    wrapperName.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9_]")));
    if (!findVisibleItem(_rootItem, wrapperName)) {
        QTest::qFail(qPrintable(QStringLiteral("Settings page not found: %1").arg(wrapperName)), __FILE__, __LINE__);
        return false;
    }
    return true;
}

bool QmlUITestBase::ignoreSoftwareBackendWarnings()
{
    // The live window's renderer interface, because QQuickWindow::graphicsApi() does not reflect the
    // QT_QUICK_BACKEND=software adaptation
    const QSGRendererInterface* const rif = _window ? _window->rendererInterface() : nullptr;
    if (!rif) {
        return false;
    }
    if (!QSGRendererInterface::isApiRhiBased(rif->graphicsApi())) {
        ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("isApiRhiBased")));
        ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("Qt Quick 3D is not functional")));
    }
    return true;
}

void QmlUITestBase::runWithMockLink(const MockVehicleFixture::Start& factory, const std::function<void(QPointer<MockLink>, Vehicle*)>& body)
{
    QVERIFY_NO_FAILURE(startUI());

    const auto cleanup = qScopeGuard([this] {
        disconnectMockLink();
        stopUI();
    });

    Vehicle* vehicle = nullptr;
    const QPointer<MockLink> mockLink = connectMockLinkAndWaitReady(factory, vehicle);
    if (mockLink) {
        body(mockLink, vehicle);
    }
}

void QmlUITestBase::disconnectMockLink()
{
    mockVehicles().disconnect();
}

QPointer<MockLink> QmlUITestBase::connectMockLinkAndWaitReady(const MockVehicleFixture::Start& factory, Vehicle*& vehicleOut)
{
    const bool ready = mockVehicles().connect(factory, MockVehicleFixture::WaitFor::Parameters);
    vehicleOut = ready ? mockVehicles().vehicle() : nullptr;
    return ready ? mockVehicles().link() : nullptr;
}
