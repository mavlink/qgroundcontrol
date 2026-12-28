#include "QmlUITestBase.h"

#include <functional>

#include <QtCore/QCoreApplication>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QVariant>
#include <QtCore/QtMath>
#include <QtGui/QImage>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlExpression>
#include <QtQml/QQmlIncubationController>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGRendererInterface>
#include <QtQuickControls2/QQuickStyle>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "ColoredSvgImageProvider.h"
#include "Fact.h"
#include "FlyViewSettings.h"
#include "GeoMapCamera.h"
#include "MAVLinkProtocol.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "PlanViewSettings.h"
#include "QGCApplication.h"
#include "QGCCorePlugin.h"
#include "QGCFileDialogController.h"
#include "QGCImageProvider.h"
#include "QGroundControlQmlGlobal.h"
#include "SettingsManager.h"
#include "Vehicle.h"

// Bounded real-time window for render/GC/deferred-delete settle drains during UI teardown.
// These have no observable completion condition in offscreen mode (the render loop never
// self-pumps), so we drain events for a fixed, minimal interval instead.
static constexpr int kSettleDrainMs = 100;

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

static QQuickItem* findVisibleItemImmediate(QQuickItem* root, const QString& objectName)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        return root;
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findVisibleItemImmediate(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

QQuickItem* QmlUITestBase::findItem(QQuickItem* root, const QString& objectName)
{
    if (!root) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        return root;
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findItem(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

QQuickItem* QmlUITestBase::findVisibleItem(QQuickItem* root, const QString& objectName, int timeoutMs)
{
    // Each poll walks the whole item tree, so poll less often than QTest::qWaitFor would
    constexpr qint64 pollIntervalMs = 50;
    const QDeadlineTimer deadline(qMax(timeoutMs, 0));
    while (true) {
        if (auto* item = findVisibleItemImmediate(root, objectName)) {
            return item;
        }
        if (deadline.hasExpired()) {
            return nullptr;
        }
        QTest::qWait(static_cast<int>(qMin(pollIntervalMs, deadline.remainingTime())));
    }
}

QList<QQuickItem*> QmlUITestBase::virtualJoystickPads(QQuickItem* root)
{
    if (!root || !root->isVisible()) {
        return {};
    }
    if (root->property("touchActive").isValid()) {
        return {root};
    }
    QList<QQuickItem*> pads;
    for (QQuickItem* const child : root->childItems()) {
        pads.append(virtualJoystickPads(child));
    }
    return pads;
}

void QmlUITestBase::startUI()
{
    // Initialise subsystems needed for the full QML UI
    // setStyle() must only be called once per process; subsequent calls after
    // any QML engine has loaded produce an "must be called before loading QML"
    // warning that would trip the strict-mode log check.
    static bool s_styleSet = false;
    if (!s_styleSet) {
        QQuickStyle::setStyle("Basic");
        s_styleSet = true;
    }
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
    QVERIFY2(expectSoftwareBackendWarnings(/*strict*/ false).has_value(), "No renderer interface on the main window");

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
}

void QmlUITestBase::stopUI()
{
    if (_window) {
        if (QTest::currentTestFailed()) {
            // cleanup() comes too late for these
            _saveFailureScreenshot();
            dumpFailureContextIfTestFailed(QStringLiteral("before the window closes"));
        }
        if (!_window->close()) {
            // MainWindow vetoed the close to prompt about unsaved work; the prompt is irrelevant to teardown
            _window->hide();
        }
        (void) QTest::qWaitFor([this] { return !_window->isVisible(); }, TestTimeout::shortMs());
        // No observable post-close condition: this is a bounded render/deferred-delete settle
        // drain (offscreen render loop never self-pumps). Drain real-time so queued
        // deleteLater()/timer events fire before the window is deleted.
        QElapsedTimer settle;
        settle.start();
        while (settle.elapsed() < kSettleDrainMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }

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

    // Force GC and event processing so QML releases references to C++ singletons
    // (e.g. SettingsFacts) before the engine is destroyed.  Without this,
    // QQmlData attached to those objects fires stale binding updates during
    // Q_APPLICATION_STATIC teardown and crashes. No observable condition: bounded settle drain.
    QElapsedTimer gcSettle;
    gcSettle.start();
    while (gcSettle.elapsed() < kSettleDrainMs) {
        _engine->collectGarbage();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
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

void QmlUITestBase::_saveFailureScreenshot()
{
    QString name = QStringLiteral("%1_%2").arg(objectName(), QString::fromUtf8(QTest::currentTestFunction()));
    if (const char* const row = QTest::currentDataTag()) {
        name += QLatin1Char('_') + QString::fromUtf8(row);
    }
    static const QRegularExpression unsafeCharacters(QStringLiteral("[^A-Za-z0-9_.-]+"));
    name.replace(unsafeCharacters, QStringLiteral("-"));

    const QDir dir(QDir::temp().filePath(QStringLiteral("failure-screenshots")));
    const QString path = dir.filePath(name + QStringLiteral(".png"));
    if (dir.mkpath(QStringLiteral(".")) && _window->grabWindow().save(path)) {
        qCWarning(UnitTestLog).noquote() << "Screenshot of the failed test:" << path;
    } else {
        qCWarning(UnitTestLog).noquote() << "Could not save a screenshot of the failed test to" << path;
    }
}

QString QmlUITestBase::failureContextSummary() const
{
    QStringList lines{UnitTest::failureContextSummary()};
    if (_window) {
        const QRectF windowRect(QPointF(), _window->size());
        QStringList names;
        const std::function<void(const QQuickItem*)> addVisible = [&](const QQuickItem* item) {
            if (!item->isVisible()) {
                return;
            }
            if (!item->objectName().isEmpty() && windowRect.intersects(sceneRect(item))) {
                names.append(item->objectName());
            }
            const QList<QQuickItem*> children = item->childItems();
            for (const QQuickItem* const child : children) {
                addVisible(child);
            }
        };
        addVisible(_window->contentItem());
        lines.append(QStringLiteral("Items in view: %1").arg(names.join(QStringLiteral(", "))));
    }
    return lines.join(QLatin1Char('\n'));
}

void QmlUITestBase::_verifyFileDialogTestHookConsumed()
{
    if (QGCFileDialogController::testHookArmed()) {
        QGCFileDialogController::takeTestNextFile();  // clear so later tests aren't contaminated
        QTest::qFail("file dialog test hook was armed but never consumed by a dialog", __FILE__, __LINE__);
    }
}

bool QmlUITestBase::clickButton(const QString& objectName)
{
    QQuickItem* btn = findVisibleItem(_rootItem, objectName);
    if (!btn) {
        return false;
    }
    return _clickItemAt(btn, 0.5, 0.5, objectName);
}

bool QmlUITestBase::isItemLoaded(const QQuickItem* item)
{
    for (const QQuickItem* parent = item->parentItem(); parent; parent = parent->parentItem()) {
        // A Loader adds its content to the scene while it creates it, and sets its item once that is done
        if (parent->inherits("QQuickLoader") && !parent->property("item").value<QObject*>()) {
            return false;
        }
    }
    return true;
}

// Scene position of a point in an item, given as fractions of its size. Positioners lay out their children in a polish
// pass that has not necessarily run yet (e.g. layer switcher choices fading in inside a RightToLeft Row report the Row
// origin until polished), so flush pending polish up the ancestor chain first.
static QPointF _polishedScenePoint(QQuickItem* item, qreal fractionX, qreal fractionY)
{
    for (QQuickItem* ancestor = item; ancestor; ancestor = ancestor->parentItem()) {
        ancestor->ensurePolished();
    }
    return item->mapToScene(QPointF(item->width() * fractionX, item->height() * fractionY));
}

bool QmlUITestBase::waitForItemReady(QQuickItem* item, const QString& objectName)
{
    // Input at a stale position silently lands on the wrong item, so require the position to be identical across two
    // consecutive event-loop passes: animated reflows have finished then too.
    const QPointer<QQuickItem> guarded(item);
    QPointF lastPos(qQNaN(), qQNaN());
    const bool ready = waitForCondition(
        [&] {
            if (!guarded) {
                return true;  // Reported below
            }
            const QPointF pos = _polishedScenePoint(guarded, 0.5, 0.5);
            const bool stable = (pos == lastPos);
            lastPos = pos;
            return stable && isItemLoaded(guarded);
        },
        TestTimeout::mediumMs(), QStringLiteral("%1 ready for input").arg(objectName));
    if (!guarded) {
        QTest::qFail(qPrintable(QStringLiteral("%1 destroyed while waiting until it is ready for input").arg(objectName)), __FILE__, __LINE__);
        return false;
    }
    return ready;  // waitForCondition has logged a timeout
}

bool QmlUITestBase::_clickItemAt(QQuickItem* item, qreal fractionX, qreal fractionY, const QString& objectName)
{
    if (!waitForItemReady(item, objectName)) {
        return false;
    }

    // QTest::mouseClick warns and drops clicks outside the window (valid range is
    // 0..width-1 / 0..height-1); a centre exactly on the bottom edge is outside.
    // Fail loudly here instead of letting the dropped click surface as an
    // unrelated failure (or silent no-op) later in the test. Validate in
    // floating-point space and convert by truncation: rounding could push an
    // in-window position like x=799.6 in an 800px window to the invalid x=800.
    const QPointF scenePos = _polishedScenePoint(item, fractionX, fractionY);
    if (scenePos.x() < 0 || scenePos.x() >= _window->width() || scenePos.y() < 0 || scenePos.y() >= _window->height()) {
        QTest::qFail(qPrintable(QStringLiteral("%1 click point (%2, %3) is outside the window (%4x%5)")
                                    .arg(objectName)
                                    .arg(scenePos.x())
                                    .arg(scenePos.y())
                                    .arg(_window->width())
                                    .arg(_window->height())),
                     __FILE__, __LINE__);
        return false;
    }
    const QPoint clickPoint(qFloor(scenePos.x()), qFloor(scenePos.y()));

    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, clickPoint);
    return true;
}

bool QmlUITestBase::clickItemFraction(const QString& objectName, qreal fractionX, qreal fractionY)
{
    // Fail loudly on nonsense fractions rather than silently clicking outside
    // the item (which would surface as an unrelated failure later in the test)
    if (!qIsFinite(fractionX) || !qIsFinite(fractionY) || (fractionX < 0) || (fractionX > 1) || (fractionY < 0) || (fractionY > 1)) {
        QTest::qFail(qPrintable(QStringLiteral("clickItemFraction: fractions out of [0,1]: (%1, %2)").arg(fractionX).arg(fractionY)), __FILE__, __LINE__);
        return false;
    }
    QQuickItem* item = findVisibleItem(_rootItem, objectName);
    if (!item) {
        return false;
    }
    return _clickItemAt(item, fractionX, fractionY, objectName);
}

QmlUITestBase::FlyViewGeoMap QmlUITestBase::flyViewGeoMap()
{
    FlyViewGeoMap geoMap;
    geoMap.viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::longMs());
    if (geoMap.viewport) {
        geoMap.map = geoMap.viewport->parentItem();
        geoMap.camera = geoMap.map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    }
    if (!geoMap.camera) {
        QTest::qFail(geoMap.viewport ? "Fly view has no GeoMapCamera" : "Fly view GeoMap viewport not visible", __FILE__, __LINE__);
    }
    return geoMap;
}

QmlUITestBase::PlanViewGeoMap QmlUITestBase::planViewGeoMap()
{
    PlanViewGeoMap geoMap;
    geoMap.map = findVisibleItem(_rootItem, QStringLiteral("planView_map"), TestTimeout::longMs());
    if (geoMap.map) {
        geoMap.camera = geoMap.map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    }
    if (!geoMap.camera) {
        QTest::qFail(geoMap.map ? "Plan view has no GeoMapCamera" : "planView_map not visible", __FILE__, __LINE__);
    }
    return geoMap;
}

QQuickItem* QmlUITestBase::findVisibleItemScrolled(const QString& objectName, const QString& flickableObjectName)
{
    QQuickItem* flickable = findVisibleItem(_rootItem, flickableObjectName);
    if (!flickable) {
        return nullptr;
    }

    // Fast path: delegate already instantiated somewhere in the visual tree
    QQuickItem* item = findVisibleItemImmediate(_rootItem, objectName);
    if (item) {
        return scrollIntoView(item, flickableObjectName) ? item : nullptr;
    }

    // Virtualized delegates only exist for rows near the viewport. Step the
    // flickable through its content range to force the target row to instantiate.
    const double viewportHeight = flickable->height();
    if (viewportHeight <= 0) {
        return nullptr;  // not laid out yet: stepping cannot advance
    }
    // Iteration cap guards against content that grows as delegates instantiate
    constexpr int kMaxScrollSteps = 100;
    double y = 0;
    for (int step = 0; step < kMaxScrollSteps; step++, y += viewportHeight) {
        const double maxContentY = qMax(0.0, flickable->property("contentHeight").toDouble() - viewportHeight);
        const double clampedY = qMin(y, maxContentY);
        flickable->setProperty("contentY", clampedY);
        item = findVisibleItem(_rootItem, objectName, 100);
        if (item) {
            return scrollIntoView(item, flickableObjectName) ? item : nullptr;
        }
        if (clampedY >= maxContentY) {
            break;
        }
    }
    return nullptr;
}

bool QmlUITestBase::clickButtonScrolled(const QString& objectName, const QString& flickableObjectName)
{
    if (!findVisibleItemScrolled(objectName, flickableObjectName)) {
        return false;
    }
    return clickButton(objectName);
}

QRectF QmlUITestBase::sceneRect(const QQuickItem* item)
{
    return item->mapRectToScene(item->boundingRect());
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

void QmlUITestBase::dragMouse(const QPoint& from, const QPoint& to, Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
    QTest::mousePress(_window, button, modifiers, from);
    constexpr int steps = 10;
    for (int i = 1; i <= steps; i++) {
        QTest::mouseMove(_window, from + (((to - from) * i) / steps));
    }
    QTest::mouseRelease(_window, button, modifiers, to);
}

// Recursively search the visible item tree for an item with the given
// objectName whose "text" property contains the given substring. Used to
// locate a specific dialog by its title label.
static QQuickItem* _findVisibleItemWithText(QQuickItem* root, const QString& objectName, const QString& textSubstring)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        const QVariant textProp = root->property("text");
        if (textProp.isValid() && textProp.toString().contains(textSubstring)) {
            return root;
        }
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = _findVisibleItemWithText(child, objectName, textSubstring)) {
            return found;
        }
    }
    return nullptr;
}

bool QmlUITestBase::dialogVisible(const QString& titleSubstring)
{
    return _findVisibleItemWithText(_rootItem, QStringLiteral("popupDialog_title"), titleSubstring) != nullptr;
}

bool QmlUITestBase::waitForDialog(const QString& titleSubstring, int timeoutMs)
{
    return waitForCondition([this, &titleSubstring] { return dialogVisible(titleSubstring); }, timeoutMs, QStringLiteral("dialog '%1'").arg(titleSubstring));
}

bool QmlUITestBase::acceptDialog(int timeoutMs)
{
    if (!findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton"), timeoutMs)) {
        return false;
    }
    return clickButton(QStringLiteral("popupDialog_acceptButton"));
}

bool QmlUITestBase::rejectDialog(int timeoutMs)
{
    if (!findVisibleItem(_rootItem, QStringLiteral("popupDialog_rejectButton"), timeoutMs)) {
        return false;
    }
    return clickButton(QStringLiteral("popupDialog_rejectButton"));
}

// Format a property value for failure messages: quote strings, otherwise use
// QVariant's string form ("true"/"false" for bools).
static QString _displayValue(const QVariant& value)
{
    if (value.typeId() == QMetaType::QString) {
        return QStringLiteral("'%1'").arg(value.toString());
    }
    return value.toString();
}

bool QmlUITestBase::_verifyItemProperty(const QString& objectName, const char* propertyName, const QVariant& expectedValue, const QString& context)
{
    // Item discovery is as asynchronous as state propagation (view transitions,
    // Loaders); poll for the item with the same ceiling as the state check.
    // findVisibleItem returns immediately once the item exists.
    QQuickItem* item = findVisibleItem(_rootItem, objectName);
    if (!item) {
        QTest::qFail(qPrintable(QStringLiteral("%1: item not found: %2").arg(context, objectName)), __FILE__, __LINE__);
        return false;
    }

    // An invalid QVariant silently converts to false/"", which would make a
    // false/empty expected value pass vacuously on an item without the property.
    if (!item->property(propertyName).isValid()) {
        QTest::qFail(qPrintable(QStringLiteral("%1: %2 has no '%3' property").arg(context, objectName, QLatin1String(propertyName))), __FILE__, __LINE__);
        return false;
    }

    // Guard against the item being destroyed while waiting (e.g. view rebuilds)
    const QPointer<QQuickItem> guardedItem(item);

    // State changes propagate through bindings; allow them to settle
    const bool matched = waitForCondition([guardedItem, propertyName, expectedValue] { return guardedItem && (guardedItem->property(propertyName) == expectedValue); },
                                          TestTimeout::mediumMs(), QStringLiteral("%1 %2 == %3").arg(objectName, QLatin1String(propertyName), _displayValue(expectedValue)));
    if (!matched) {
        QTest::qFail(qPrintable(QStringLiteral("%1: %2 expected %3=%4 but was %5")
                                    .arg(context, objectName, QLatin1String(propertyName), _displayValue(expectedValue),
                                         guardedItem ? _displayValue(guardedItem->property(propertyName)) : QStringLiteral("<item destroyed>"))),
                     __FILE__, __LINE__);
        return false;
    }
    return true;
}

bool QmlUITestBase::verifyEnabled(const QString& objectName, bool expectedEnabled, const QString& context)
{
    return _verifyItemProperty(objectName, "enabled", expectedEnabled, context);
}

bool QmlUITestBase::verifyProperty(const QString& objectName, const char* propertyName, const QVariant& expectedValue, const QString& context)
{
    return _verifyItemProperty(objectName, propertyName, expectedValue, context);
}

bool QmlUITestBase::verifyVisibility(const QString& objectName, bool expectedVisible, const QString& context)
{
    const bool result = waitForCondition([this, objectName, expectedVisible] { return (findVisibleItem(_rootItem, objectName, 0) != nullptr) == expectedVisible; },
                                         TestTimeout::mediumMs(), QStringLiteral("%1 %2").arg(objectName, expectedVisible ? QStringLiteral("visible") : QStringLiteral("absent")));
    if (!result) {
        QTest::qFail(
            qPrintable(QStringLiteral("%1: %2 expected %3").arg(context, objectName, expectedVisible ? QStringLiteral("visible") : QStringLiteral("absent"))), __FILE__, __LINE__);
    }
    return result;
}

bool QmlUITestBase::verifyPrimary(const QString& objectName, bool expectedPrimary, const QString& context)
{
    return _verifyItemProperty(objectName, "primary", expectedPrimary, context);
}

// On Linux CI (xvfb + llvmpipe) CMake gives View3D tests a real RHI OpenGL
// backend so View3D genuinely renders. Where the harness still forces the
// software backend (e.g. macOS offscreen), View3D cannot render — the scene
// graph objects still instantiate — and Qt emits two known warnings when a
// frame renders a View3D. In strict mode, assert those warnings actually
// occur (rather than silently ignoring them) so a Qt behavior change is
// caught; ignore absorbs nondeterministic repeats from subsequent render
// passes. Detection must use the live window's renderer interface:
// QQuickWindow::graphicsApi() does not reflect the QT_QUICK_BACKEND=software
// adaptation.
std::optional<bool> QmlUITestBase::expectSoftwareBackendWarnings(bool strict)
{
    if (!_window) {
        return std::nullopt;  // called outside the startUI()/stopUI() window
    }
    const QSGRendererInterface* const rif = _window->rendererInterface();
    if (!rif) {
        return std::nullopt;
    }
    const bool rhiBased = QSGRendererInterface::isApiRhiBased(rif->graphicsApi());
    if (!rhiBased) {
        if (strict) {
            // expect asserts each warning occurs at least once (verified at the
            // end of the test); each verify consumes only ONE captured message,
            // and Qt repeats the pair a nondeterministic number of times (once
            // per View3D init/render pass), so ignore absorbs the surplus repeats
            // that would otherwise fail strict mode.
            expectLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("isApiRhiBased")));
            expectLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("Qt Quick 3D is not functional")));
        }
        ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("isApiRhiBased")));
        ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("Qt Quick 3D is not functional")));
    }
    return rhiBased;
}

bool QmlUITestBase::verifyChecked(const QString& objectName, bool expectedChecked, const QString& context)
{
    return _verifyItemProperty(objectName, "checked", expectedChecked, context);
}

bool QmlUITestBase::verifyText(const QString& objectName, const QString& expectedText, const QString& context)
{
    return _verifyItemProperty(objectName, "text", expectedText, context);
}

bool QmlUITestBase::scrollIntoView(QQuickItem* item, const QString& flickableObjectName)
{
    if (!item || !_rootItem || !_window) {
        return false;
    }

    QQuickItem* flickable = findVisibleItem(_rootItem, flickableObjectName);
    if (!flickable) {
        return false;
    }

    // Scroll until the item's centre sits inside the flickable's clickable region
    // and stays there. A single scroll is not enough: expand/collapse reflows and
    // pending polish passes can shift content after contentY is applied (a row that
    // was centred can end up hanging past the window edge where clicks are dropped).
    // Each poll flushes polish, re-checks containment, and re-issues the scroll if
    // the item has drifted out again; success requires the centre to be stable in
    // the clickable region across two consecutive event-loop passes.
    //
    // The clickable region is the viewport clipped to the window, inset by 1px
    // because QRectF::contains includes edges: a centre exactly on the window's
    // bottom edge (y == height) maps to a click outside the window's valid
    // 0..height-1 range.
    const QPointer<QQuickItem> guardedItem(item);
    const QPointer<QQuickItem> guardedFlickable(flickable);
    QPointF lastCenter(qQNaN(), qQNaN());
    const bool settled = waitForCondition(
        [&] {
            if (!guardedItem || !guardedFlickable) {
                return false;
            }
            for (QQuickItem* ancestor = guardedItem; ancestor; ancestor = ancestor->parentItem()) {
                ancestor->ensurePolished();
            }
            const QPointF sceneCenter = guardedItem->mapToScene(QPointF(guardedItem->width() / 2, guardedItem->height() / 2));
            const QRectF flickableViewport(guardedFlickable->mapToScene(QPointF(0, 0)), QSizeF(guardedFlickable->width(), guardedFlickable->height()));
            const QRectF windowRect(0, 0, _window->width(), _window->height());
            const QRectF clickableViewport = flickableViewport.intersected(windowRect).adjusted(1, 1, -1, -1);

            const bool stable = (sceneCenter == lastCenter);
            lastCenter = sceneCenter;
            if (clickableViewport.contains(sceneCenter)) {
                return stable;
            }

            // mapToItem gives a viewport-relative position (already offset by contentY).
            // Add current contentY to get the absolute content-space position, then
            // target a contentY that centres the item in the flickable.
            const QPointF itemInFlickable = guardedItem->mapToItem(guardedFlickable, QPointF(0, 0));
            const double currentContentY = guardedFlickable->property("contentY").toDouble();
            const double absoluteY = itemInFlickable.y() + currentContentY;
            const double targetY = absoluteY + guardedItem->height() / 2.0 - guardedFlickable->height() / 2.0;
            const double maxContentY = guardedFlickable->property("contentHeight").toDouble() - guardedFlickable->height();
            guardedFlickable->setProperty("contentY", qBound(0.0, targetY, qMax(0.0, maxContentY)));
            return false;
        },
        TestTimeout::shortMs(), QStringLiteral("scrollIntoView settled"));
    if (!settled) {
        // Record a test failure (as the pre-refactor QTRY_VERIFY_WITH_TIMEOUT did)
        // rather than letting a click on a still-clipped item surface as a
        // harder-to-diagnose failure later in the test.
        QTest::qFail(qPrintable(QStringLiteral("scrollIntoView: item never settled inside flickable %1").arg(flickableObjectName)), __FILE__, __LINE__);
        return false;
    }
    return true;
}

void QmlUITestBase::runWithMockLink(const std::function<MockLink*()>& factory, const std::function<void(QPointer<MockLink>, Vehicle*)>& body)
{
    QVERIFY_NO_FAILURE(startUI());

    Vehicle* vehicle = nullptr;
    QPointer<MockLink> mockLink = connectMockLinkAndWaitReady(factory, vehicle);
    if (!mockLink) {
        return;
    }

    const auto cleanup = qScopeGuard([&] {
        disconnectMockLink(mockLink);
        stopUI();
    });

    body(mockLink, vehicle);
}

void QmlUITestBase::disconnectMockLink(QPointer<MockLink> mockLink)
{
    disconnectAdditionalVehicles();
    if (!mockLink) {
        return;
    }

    mockLink->disconnect();
    // QSignalSpy::wait returns immediately once the test has failed, so poll
    MultiVehicleManager* const vehicleMgr = MultiVehicleManager::instance();
    QVERIFY2(QTest::qWaitFor([vehicleMgr] { return !vehicleMgr->activeVehicle(); }, TestTimeout::mediumMs()), "Timeout waiting for vehicle disconnection");
}

QPointer<MockLink> QmlUITestBase::connectMockLinkAndWaitReady(const std::function<MockLink*()>& factory, Vehicle*& vehicleOut)
{
    vehicleOut = nullptr;

    QPointer<MockLink> mockLink = factory();
    if (!mockLink) {
        QTest::qFail("Failed to start MockLink", __FILE__, __LINE__);
        return {};
    }

    // Helper: disconnect the MockLink and return {} so callers never receive a
    // live link they cannot clean up (the caller's qScopeGuard is not yet active).
    const auto failAndDisconnect = [&](const char* msg) -> QPointer<MockLink> {
        QTest::qFail(msg, __FILE__, __LINE__);
        mockLink->disconnect();
        return {};
    };

    const MultiVehicleManager* const vehicleMgr = MultiVehicleManager::instance();
    if (!waitForCondition([vehicleMgr] { return vehicleMgr->activeVehicle() != nullptr; }, TestTimeout::longMs(), QStringLiteral("active vehicle"))) {
        return failAndDisconnect("Timeout waiting for vehicle connection");
    }
    const QPointer<Vehicle> vehicle = vehicleMgr->activeVehicle();
    if (!waitForCondition([&vehicle] { return vehicle && vehicle->isInitialConnectComplete(); }, TestTimeout::longMs(), QStringLiteral("initial connect"))) {
        return failAndDisconnect("Timeout waiting for initial connect");
    }
    if (!waitForCondition([vehicleMgr] { return vehicleMgr->parameterReadyVehicleAvailable(); }, TestTimeout::longMs(), QStringLiteral("parameters ready"))) {
        return failAndDisconnect("Timeout waiting for parameters to be ready");
    }

    vehicleOut = vehicle;
    return mockLink;
}
