#include "UnitTest.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>

#include <QtCore/QDateTime>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtCore/QMetaMethod>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtQml/QQmlEngine>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AutoPilotPlugin.h"
#include "ColoredSvgImageProvider.h"
#include "Fact.h"
#include "FatalStack.h"
#include "FirmwarePluginManager.h"
#include "InitialConnectStateMachine.h"
#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "LinkManager.h"
#include "LogEntry.h"
#include "LogManager.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCApplication.h"
#include "QmlObjectListModel.h"
#include "SettingsFact.h"
#include "SettingsManager.h"
#include "UnitTestLabels.h"
#include "Vehicle.h"
#include "VehicleComponent.h"
#include "VehicleLinkManager.h"

namespace {

constexpr int kFileCompareBufferSize = 8192;

std::unique_ptr<QQmlEngine> s_qmlEngine;

}  // anonymous namespace

// ============================================================================
// UnitTest Implementation
// ============================================================================

UnitTest::UnitTest(QObject* parent)
    : UnitTestBase(parent)
{}

UnitTest::~UnitTest()
{
    // Only assert if actual test methods were run (init was called)
    // This handles the case where a base class is accidentally registered
    // or a test class has no test methods
    if (_unitTestRun && _initCalled) {
        Q_ASSERT(_cleanupCalled);
    }
}

bool UnitTest::Registration::matchesLabels(const QStringList& labels) const
{
    if (labels.isEmpty()) {
        return true;
    }
    const QStringList own = QGCUnitTest::testLabels().value(name);
    return std::ranges::any_of(labels, [&own](const QString& label) { return own.contains(label, Qt::CaseInsensitive); });
}

QList<UnitTest::Registration>& UnitTest::_testList()
{
    static QList<Registration> tests;
    return tests;
}

QString& UnitTest::_outputFile()
{
    static QString outputFile;
    return outputFile;
}

void UnitTest::setOutputFile(const QString& outputFile)
{
    _outputFile() = outputFile;
}

QStringList UnitTest::registeredTests(const QStringList& labelFilter)
{
    QStringList names;
    for (const Registration& test : _testList()) {
        if (test.matchesLabels(labelFilter)) {
            names.append(test.name);
        }
    }
    return names;
}

int UnitTest::testCount()
{
    return _testList().size();
}

QStringList UnitTest::registeredLightweightTests(const QStringList& labelFilter)
{
    QStringList names;
    for (const Registration& test : _testList()) {
        if (test.kind == UnitTestKind::Lightweight && test.matchesLabels(labelFilter)) {
            names.append(test.name);
        }
    }
    return names;
}

QStringList UnitTest::standaloneTests()
{
    QStringList names;
    for (const Registration& test : _testList()) {
        if (test.kind == UnitTestKind::Standalone) {
            names.append(test.name);
        }
    }
    return names;
}

bool UnitTest::isLightweightTest(QStringView testName)
{
    for (const Registration& test : _testList()) {
        if (testName == test.name) {
            return test.kind == UnitTestKind::Lightweight;
        }
    }
    return false;
}

void UnitTest::setVerbose(bool verbose)
{
    TestDebug::setVerbose(verbose);
}

bool UnitTest::isVerbose()
{
    return TestDebug::isVerbose();
}

QQmlEngine* UnitTest::sharedQmlEngine()
{
    if (!s_qmlEngine) {
        s_qmlEngine = std::make_unique<QQmlEngine>();
        s_qmlEngine->addImportPath(QStringLiteral("qrc:/qml"));
        s_qmlEngine->addImageProvider(QLatin1String(ColoredSvgImageProvider::ProviderId), new ColoredSvgImageProvider());
    }
    return s_qmlEngine.get();
}

VehicleComponent* UnitTest::findVehicleComponent(Vehicle* vehicle, const QString& name)
{
    if (!vehicle || !vehicle->autopilotPlugin()) {
        return nullptr;
    }

    const QVariantList components = vehicle->autopilotPlugin()->vehicleComponents();
    for (const QVariant& compVariant : components) {
        auto* comp = compVariant.value<VehicleComponent*>();
        if (comp && (comp->name() == name)) {
            return comp;
        }
    }
    return nullptr;
}

QStringList UnitTest::testFunctionNames(const QObject* test, TestShard shard)
{
    // Mirrors QTest's isValidSlot(): private, parameterless void slots other than _data and fixture slots
    QStringList names;
    const QMetaObject* const metaObject = test->metaObject();
    for (int i = 0; i < metaObject->methodCount(); ++i) {
        const QMetaMethod method = metaObject->method(i);
        if ((method.access() != QMetaMethod::Private) || (method.parameterCount() != 0) || (method.returnType() != QMetaType::Void) || (method.methodType() != QMetaMethod::Slot)) {
            continue;
        }
        const QByteArray name = method.name();
        if (name.isEmpty() || name.endsWith("_data") || (name == "initTestCase") || (name == "cleanupTestCase") || (name == "init") || (name == "cleanup")) {
            continue;
        }
        names.append(QString::fromLatin1(name));
    }

    if (shard.count == 0) {
        return names;
    }
    QStringList shardNames;
    for (qsizetype i = shard.index - 1; i < names.size(); i += shard.count) {
        shardNames.append(names.at(i));
    }
    return shardNames;
}

QString UnitTest::testOutputFileName(const QString& outputFile, const QString& testName, TestShard shard)
{
    QString suffix = QStringLiteral("-") + testName;
    if (shard.count > 0) {
        suffix += QStringLiteral(".%1").arg(shard.index);
    }

    QString fileName = outputFile;
    if (fileName.endsWith(QStringLiteral(".xml"))) {
        fileName.insert(fileName.length() - 4, suffix);
    } else {
        fileName += suffix + QStringLiteral(".xml");
    }
    return fileName;
}

QString UnitTest::slowestFunctions(QList<FunctionTime> times)
{
    constexpr qsizetype kMaxFunctions = 3;
    (void) times.removeIf([](const FunctionTime& function) { return function.time < std::chrono::seconds(1); });
    std::ranges::stable_sort(times, std::ranges::greater{}, &FunctionTime::time);

    QStringList slowest;
    for (const FunctionTime& function : std::as_const(times).first(std::min(times.size(), kMaxFunctions))) {
        slowest.append(QStringLiteral("%1 s %2").arg(function.time.count() / 1000.0, 0, 'f', 1).arg(function.name));
    }
    return slowest.join(QStringLiteral(", "));
}

int UnitTest::run(QStringView singleTest, const QString& outputFile, const QStringList& labelFilter, TestShard shard)
{
    int ret = 0;
    int passed = 0;
    int failed = 0;
    int skipped = 0;
    QElapsedTimer totalTimer;
    totalTimer.start();

    // Set output file if provided
    if (!outputFile.isEmpty()) {
        setOutputFile(outputFile);
    }

    // Print header
    qCInfo(UnitTestLog) << "═══════════════════════════════════════════════════════════════";
    qCInfo(UnitTestLog) << " QGroundControl Unit Tests";
    qCInfo(UnitTestLog) << "═══════════════════════════════════════════════════════════════";

    if (isVerbose()) {
        qCInfo(UnitTestLog) << "Verbose mode enabled (QGC_TEST_VERBOSE=1)";
    }

    QStringList failedTests;

    for (const Registration& registration : _testList()) {
        const bool shouldRun = singleTest.isEmpty() ? registration.kind != UnitTestKind::Standalone && registration.matchesLabels(labelFilter) : singleTest == registration.name;
        if (!shouldRun) {
            skipped++;
            continue;
        }

        // Clear debug messages before each test class
        TestDebug::clearMessages();
        const auto test = registration.create();
        test->setObjectName(registration.name);

        bool maxWarningsOk = false;
        const int configuredMaxWarnings = qEnvironmentVariableIntValue("QGC_TEST_MAXWARNINGS", &maxWarningsOk);
        const int maxWarnings = (maxWarningsOk && configuredMaxWarnings >= 0) ? configuredMaxWarnings : 1000;

        QStringList args;
        args << "*" << "-maxwarnings" << QString::number(maxWarnings);

        // Add JUnit XML output if configured
        if (!_outputFile().isEmpty()) {
            args << "-o" << (testOutputFileName(_outputFile(), test->objectName(), shard) + QStringLiteral(",junitxml"));
        }

        if (shard.count > 0) {
            const QStringList shardFunctions = testFunctionNames(test.get(), shard);
            if (shardFunctions.isEmpty()) {
                qCWarning(UnitTestLog) << "Shard" << shard.index << "of" << shard.count << "selects no functions of" << test->objectName() << "- lower its SHARDS count";
                failed++;
                failedTests.append(test->objectName());
                ret++;
                continue;
            }
            args << shardFunctions;
        }

        QElapsedTimer testTimer;
        testTimer.start();

        const int testResult = QTest::qExec(test.get(), args);
        // Not left to the end of the process, where the application it uses is gone
        s_qmlEngine.reset();

        const qint64 elapsed = testTimer.elapsed();

        // Printed as Qt Test's own lines are, last, where CTest keeps it of a passed test's output
        const QString slowest = slowestFunctions(test->functionTimes());
        if (!slowest.isEmpty()) {
            (void) std::fprintf(stdout, "Slowest: %s\n", qPrintable(slowest));
            (void) std::fflush(stdout);
        }

        if (testResult != 0) {
            failed++;
            failedTests.append(test->objectName());

            // Print failure details
            qCWarning(UnitTestLog) << "╭─────────────────────────────────────────────────────────────╮";
            qCWarning(UnitTestLog) << "│ FAILED:" << test->objectName();
            qCWarning(UnitTestLog) << "╰─────────────────────────────────────────────────────────────╯";

            // Print recent debug messages
            const QStringList& debugMsgs = TestDebug::recentMessages();
            if (!debugMsgs.isEmpty()) {
                qCWarning(UnitTestLog) << "Recent debug output:";
                for (const QString& msg : debugMsgs) {
                    qCWarning(UnitTestLog) << "  " << msg;
                }
            }
        } else {
            passed++;
            if (isVerbose()) {
                qCInfo(UnitTestLog) << "✓" << test->objectName() << QString("(%1ms)").arg(elapsed);
            }
        }

        ret += testResult;
    }

    // Print summary
    const qint64 totalElapsed = totalTimer.elapsed();
    qCInfo(UnitTestLog) << "═══════════════════════════════════════════════════════════════";
    qCInfo(UnitTestLog) << "Test Summary";
    qCInfo(UnitTestLog) << "───────────────────────────────────────────────────────────────";
    qCInfo(UnitTestLog) << "  Passed: " << passed;
    if (failed > 0) {
        qCWarning(UnitTestLog) << "  Failed: " << failed;
    }
    if (skipped > 0) {
        qCInfo(UnitTestLog) << "  Skipped:" << skipped;
    }
    qCInfo(UnitTestLog) << "  Total:  " << (passed + failed);
    qCInfo(UnitTestLog) << "  Time:   " << QString("%1s").arg(totalElapsed / 1000.0, 0, 'f', 2);

    if (!failedTests.isEmpty()) {
        qCWarning(UnitTestLog) << "Failed tests:";
        for (const QString& name : failedTests) {
            qCWarning(UnitTestLog) << "  •" << name;
        }
    }

    qCInfo(UnitTestLog) << "═══════════════════════════════════════════════════════════════";

    return ret;
}

// ============================================================================
// Test‑time capture handler
// ============================================================================
// QTest::qExec() replaces the application message handler with its own.
// Our LogManager::msgHandler is therefore NOT called during test execution.
// We work around this by installing a thin wrapper ON TOP of QTest's handler
// inside initTestCase() and restoring it in cleanupTestCase().
// The wrapper captures messages for the test log‑capture API and then chains
// to QTest's handler so QWARN / QCRITICAL output keeps working.

static std::atomic<QtMessageHandler> s_qtestHandler{nullptr};

/// Where each critical message of the running test function first came from. GLib's, which GStreamer logs for a call
/// with a bad argument, don't name the caller.
static QBasicMutex s_criticalStacksMutex;
using CriticalStacks = QHash<QString, QString>;
Q_GLOBAL_STATIC(CriticalStacks, s_criticalStacks)

/// The warnings a suite logs outside its test functions, whose cleanup() checks only what they log themselves
static std::atomic<bool> s_inTestFunction{false};
static QBasicMutex s_suiteMessagesMutex;
Q_GLOBAL_STATIC(QList<TestLogMessage>, s_suiteMessages)

/// The offscreen and software backends of the UI tests give these for every window and frame. Printed, they made up
/// nearly all of a UI suite's output and used up its warning limit.
static bool isOffscreenNoise(const QString& msg)
{
    static constexpr std::array kPrefixes{
        QLatin1StringView("Unexpected condition met: \"QSGRendererInterface::isApiRhiBased"),
        QLatin1StringView("The Qt Quick scene is using a rendering method that is not based on QRhi"),
        QLatin1StringView("This plugin does not support propagateSizeHints"),
    };
    return std::ranges::any_of(kPrefixes, [&msg](QLatin1StringView prefix) { return msg.startsWith(prefix); });
}

static void testCaptureHandler(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    // Capture for unit‑test introspection
    LogManager::captureIfEnabled(type, context, msg);
    // The harness itself logs the context of a failure
    if (!s_inTestFunction.load(std::memory_order_relaxed) && ((type == QtWarningMsg) || (type == QtCriticalMsg)) && !isOffscreenNoise(msg) &&
        (qstrcmp(context.category, UnitTestLog().categoryName()) != 0)) {
        const QMutexLocker locker(&s_suiteMessagesMutex);
        s_suiteMessages->append({.type = type, .category = QString::fromLatin1(context.category), .message = msg});
    }
    if (type == QtCriticalMsg) {
        const QMutexLocker locker(&s_criticalStacksMutex);
        if (!s_criticalStacks->contains(msg)) {
            s_criticalStacks->insert(msg, currentStack());
        }
    }

#ifdef Q_OS_MACOS
    if (type == QtFatalMsg) {
        // Every thread's, so before QTest's handler fails the test, which ends the wait the main thread may be in
        printFatalStack();
    }
#endif

    // Chain to QTest's handler for normal test output
    const QtMessageHandler handler = s_qtestHandler.load(std::memory_order_acquire);
    if (handler && !isOffscreenNoise(msg)) {
        handler(type, context, msg);
    }
#ifndef Q_OS_MACOS
    if (type == QtFatalMsg) {
        printFatalStack();
    }
#endif
}

void UnitTest::initTestCase()
{
    // Reset test tracking state at start of each test class
    _resetTestState();

    {
        const QMutexLocker locker(&s_suiteMessagesMutex);
        s_suiteMessages->clear();
    }

    // Install the capture wrapper on top of QTest's handler
    s_qtestHandler.store(qInstallMessageHandler(testCaptureHandler), std::memory_order_release);
}

void UnitTest::cleanupTestCase()
{
    // Restore QTest's handler so qExec teardown stays consistent
    const QtMessageHandler prev = s_qtestHandler.exchange(nullptr, std::memory_order_acq_rel);
    if (prev) {
        (void) qInstallMessageHandler(prev);
    }

    // Without a test function, what the suite ignores is unknown
    if (!_initCalled) {
        return;
    }
    QString unexpected;
    {
        const QMutexLocker locker(&s_suiteMessagesMutex);
        for (const TestLogMessage& message : std::as_const(*s_suiteMessages)) {
            unexpected += describeUnlessIgnored(message);
        }
    }
    if (!unexpected.isEmpty()) {
        QFAIL(qPrintable(QStringLiteral("Unexpected log messages outside the test functions:\n%1").arg(unexpected)));
    }
}

void UnitTest::expectAppMessage(const QRegularExpression& messagePattern)
{
    expectLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, messagePattern);
}

void UnitTest::setVehicleParameter(Fact* fact, const QVariant& rawValue)
{
    QVERIFY(fact);
    if (fact->rawValue() == rawValue) {
        return;
    }

    QSignalSpy ackSpy(fact, &Fact::vehicleUpdated);
    const bool rebootNotice = fact->vehicleRebootRequired();
    if (rebootNotice) {
        qgcApp()->resetRebootMessageDebounce();
        expectAppMessage(QRegularExpression(QStringLiteral("Vehicle reboot required for changes to take effect")));
    }
    fact->setRawValue(rawValue);
    QVERIFY(waitForSignalCount(ackSpy, 1, TestTimeout::mediumMs(), fact->name()));
    if (rebootNotice) {
        verifyExpectedLogMessage();
    }
}

bool UnitTest::apmFirmwareSupported()
{
    return FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassArduPilot);
}

bool UnitTest::betaflightFirmwareSupported()
{
    return FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassBetaflight);
}

void UnitTest::init()
{
    _initCalled = true;
    UnitTestBase::init();

    // MockLink emulates an Open Drone ID device (sends OPEN_DRONE_ID_ARM_STATUS at
    // 1Hz), which makes RemoteIDManager start its periodic send timer. That timer
    // warns about the missing GCS GPS fix — but headless unit tests never have a
    // GCS GPS source, so this is expected noise. Whether the timer ticks inside a
    // given test's strict-mode capture window is timing-dependent, so without this
    // ignore the warning lands in a random test each full run, causing flaky
    // failures across many vehicle/UI tests. Ignore it globally.
    // A test that does supply a position gets the altitude warning from the same timer.
    ignoreLogMessage("Vehicle.RemoteIDManager", QtWarningMsg, QRegularExpression(QStringLiteral("^GCS GPS error:|^GCS altitude is not a WGS84 ellipsoid height")));

    // offscreen QPA exposes no GLX/EGL display, so Qt 6.11's QRhiGles2 probe can't
    // create a context and warns; UI tests use the software backend, so it's benign.
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("^QRhiGles2: Failed to create")));

    // QQuickPinchArea declares its own `enabled` property (gesture enable, distinct
    // from QQuickItem::enabled); Qt 6.11's property-cache shadow check warns once per
    // QML engine. A framework quirk, not QGC's — every UI test scene hits it.
    ignoreLogMessage("qt.qml.propertyCache.append", QtWarningMsg, QRegularExpression(QStringLiteral("QQuickPinchArea overrides a member")));

    // QtGraphs warns when a LineSeries is given the GraphsView's own axes (redundant
    // association); cosmetic, the chart still renders. Surfaces in the Analyze charts.
    ignoreLogMessage("qt.graphs2d.axis.properties", QtWarningMsg, QRegularExpression(QStringLiteral("axis already associated with")));

    // Platforms without a "Sans Serif" family (macOS) warn once per process on first QML load.
    ignoreLogMessage("qt.qpa.fonts", QtWarningMsg, QRegularExpression(QStringLiteral("Populating font family aliases")));

    // On Windows the offscreen QPA's FreeType font database looks for fonts Qt no longer ships in its lib/fonts, and
    // warns once per process when a test first lays out text.
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("^QFontDatabase: Cannot find font directory")));

    // Windows can refuse a precise timer, such as one of the longest interval. Qt then takes a coarse one, and has warned
    // of it since 6.12.1.
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("^QEventDispatcherWin32Private::registerTimer: Failed to create a precise timer")));

    // Headless software-GL (xvfb) gives GStreamer no usable X11/EGL GL context, so the
    // GL bridge disables itself and falls back to software decode — by design in tests.
    ignoreLogMessage("Video.GStreamer.HwBuffers.GstGlBridge", QtWarningMsg, QRegularExpression(QStringLiteral("GL bridge disabled")));

    // On Android, qtandroidextensions tells of loading each kind of lock, once per process: with the first test that
    // connects a vehicle or records.
    for (const QtMsgType type : {QtInfoMsg, QtDebugMsg}) {
        ignoreLogMessage("default", type, QRegularExpression(QStringLiteral("^(Preloading jni for|Ready to create jni object) \"ru/dublgis/androidhelpers/")));
    }

    // The offscreen and software backends have no RHI, so a video sink can't import frames on the GPU.
    ignoreLogMessage("qt.multimedia.threadlocalrhi", QtWarningMsg, QRegularExpression(QStringLiteral("No RHI backend")));

    // Most machines have no pressure sensor.
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend|Error Initializing Pressure Sensor")));

    // Per-test settings isolation. QGCApplication clears settings once at process startup
    // when running unit tests, but every test function of a class shares that one process,
    // so persisted QSettings values written by one test function (or left over from a prior
    // crashed run) otherwise bleed into the next. Clear the persistent store at the start of
    // every test function so each starts from an empty scope.
    {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    if (auto* const app = qgcApp()) {
        app->resetRebootMessageDebounce();
        // Settings facts also keep their values in memory across test functions.
        _saveSettings();
    }
}

void UnitTest::cleanup()
{
    _cleanupCalled = true;
    disconnectAdditionalVehicles();
    _restoreSettings();
    UnitTestBase::cleanup();
    _failOnLeftovers();
}

std::pair<Vehicle*, MockLink*> UnitTest::connectAdditionalVehicle(const std::function<MockLink*()>& start)
{
    expectAppMessage(QRegularExpression(QStringLiteral("Connected to Vehicle [0-9]+")));
    const QPointer<MockLink> link = start();
    if (!link) {
        QTest::qFail("Failed to start the MockLink of an additional vehicle", __FILE__, __LINE__);
        return {};
    }
    _additionalLinks.append(link);

    MultiVehicleManager* const vehicles = MultiVehicleManager::instance();
    const auto ready = [vehicles, id = link->vehicleId()] {
        const Vehicle* const vehicle = vehicles->getVehicleById(id);
        return vehicle && vehicle->isInitialConnectComplete();
    };
    if (!waitForCondition(ready, TestTimeout::longMs(), u"additional vehicle connected") || !link) {
        QTest::qFail("Timeout waiting for an additional vehicle", __FILE__, __LINE__);
        return {};
    }
    verifyExpectedLogMessage();
    return {vehicles->getVehicleById(link->vehicleId()), link};
}

void UnitTest::disconnectAdditionalVehicles()
{
    const QList<QPointer<MockLink>> links = std::exchange(_additionalLinks, {});
    for (const QPointer<MockLink>& link : links) {
        if (!link) {
            continue;
        }
        const quint32 id = link->vehicleId();
        link->disconnect();
        // QSignalSpy::wait returns immediately once the test has failed, so poll
        if (!QTest::qWaitFor([id] { return !MultiVehicleManager::instance()->getVehicleById(id); }, TestTimeout::longMs())) {
            QTest::qFail("Timeout waiting for an additional vehicle to go", __FILE__, __LINE__);
        }
    }
}

void UnitTest::_saveSettings()
{
    _settingsBeforeTest.clear();
    const QList<SettingsFact*> facts = SettingsManager::instance()->findChildren<SettingsFact*>();
    for (const SettingsFact* const fact : facts) {
        _settingsBeforeTest.insert(fact, fact->rawValue());
    }
}

void UnitTest::_restoreSettings()
{
    if (_settingsBeforeTest.isEmpty()) {
        return;  // init() did not get to _saveSettings()
    }

    // Restoring one setting can change another, so repeat until all have their value
    constexpr int kMaxPasses = 3;
    bool changed = true;
    for (int pass = 0; changed && (pass < kMaxPasses); ++pass) {
        changed = false;
        const QList<SettingsFact*> facts = SettingsManager::instance()->findChildren<SettingsFact*>();
        for (SettingsFact* const fact : facts) {
            // Groups create a fact on first use. Some facts get another value than their default at boot, but those
            // exist before the first test.
            const auto saved = _settingsBeforeTest.constFind(fact);
            if ((saved == _settingsBeforeTest.constEnd()) && !fact->defaultValueAvailable()) {
                continue;
            }
            const QVariant value = (saved != _settingsBeforeTest.constEnd()) ? *saved : fact->rawDefaultValue();
            if (fact->rawValue() != value) {
                fact->setRawValue(value);
                changed = true;
            }
        }
    }
    _settingsBeforeTest.clear();
}

QString UnitTest::leftovers(const MockLink* kept)
{
    if (!qgcApp()) {
        return {};
    }
    QStringList found;
    const QmlObjectListModel* const vehicles = MultiVehicleManager::instance()->vehicles();
    for (int i = 0; i < vehicles->count(); ++i) {
        const Vehicle* const vehicle = vehicles->value<const Vehicle*>(i);
        if (!kept || (static_cast<quint32>(vehicle->id()) != kept->vehicleId())) {
            found.append(QStringLiteral("vehicle %1").arg(vehicle->id()));
        }
    }
    const QList<SharedLinkInterfacePtr> links = LinkManager::instance()->links();
    for (const SharedLinkInterfacePtr& link : links) {
        if (link.get() == kept) {
            continue;
        }
        const SharedLinkConfigurationPtr config = link->linkConfiguration();
        found.append(QStringLiteral("link %1").arg(config ? config->name() : QStringLiteral("(no configuration)")));
    }
    return found.join(QStringLiteral(", "));
}

void UnitTest::_failOnLeftovers()
{
    // A vehicle goes away shortly after its link
    const auto nothingLeft = [this] { return leftovers(keptMockLink()).isEmpty(); };
    if (QTest::qWaitFor(nothingLeft, TestTimeout::shortMs())) {
        return;
    }

    // Remove them, so the next test does not start with them. That takes a kept link too.
    const QString found = leftovers(keptMockLink());
    LinkManager::instance()->disconnectAll();
    (void) QTest::qWaitFor([] { return leftovers().isEmpty(); }, TestTimeout::mediumMs());
    if (!QTest::currentTestFailed()) {
        QFAIL(qPrintable(QStringLiteral("The test left behind: %1").arg(found)));
    }
}

void UnitTest::startLogCapture()
{
    LogManager::clearCapturedMessages();
    {
        const QMutexLocker locker(&s_criticalStacksMutex);
        s_criticalStacks->clear();
    }
    LogManager::setCaptureEnabled(true);
    s_inTestFunction.store(true, std::memory_order_relaxed);
}

void UnitTest::stopLogCapture()
{
    s_inTestFunction.store(false, std::memory_order_relaxed);
    LogManager::setCaptureEnabled(false);
}

QList<TestLogMessage> UnitTest::capturedLogMessages() const
{
    const auto toMsgType = [](LogEntry::Level level) {
        switch (level) {
        case LogEntry::Debug:
            return QtDebugMsg;
        case LogEntry::Info:
            return QtInfoMsg;
        case LogEntry::Warning:
            return QtWarningMsg;
        case LogEntry::Critical:
            return QtCriticalMsg;
        case LogEntry::Fatal:
            return QtFatalMsg;
        }
        return QtDebugMsg;
    };

    const QList<LogEntry> entries = LogManager::capturedMessages();
    QList<TestLogMessage> messages;
    messages.reserve(entries.size());
    const QMutexLocker locker(&s_criticalStacksMutex);
    for (const LogEntry& entry : entries) {
        messages.append({.type = toMsgType(entry.level),
                         .category = entry.category,
                         .message = entry.message,
                         .stack = (entry.level == LogEntry::Critical) ? s_criticalStacks->value(entry.message) : QString()});
    }
    return messages;
}

QStringList UnitTest::_vehicleContext(Vehicle* vehicle, const Vehicle* activeVehicle)
{
    // The states the initial connect is in say what it is waiting for
    QStringList initialConnect;
    if (vehicle->isInitialConnectComplete()) {
        initialConnect.append(QStringLiteral("complete"));
    } else if (const auto* const machine = vehicle->findChild<InitialConnectStateMachine*>()) {
        const QSet<QAbstractState*> states = machine->configuration();
        for (const QAbstractState* const state : states) {
            initialConnect.append(state->objectName());
        }
    }

    const QString name = QStringLiteral("Vehicle %1%2").arg(vehicle->id()).arg((vehicle == activeVehicle) ? QStringLiteral(" (active)") : QString());
    QStringList lines{QStringLiteral("%1: initialConnect=%2 parametersReady=%3 communicationLost=%4")
                          .arg(name, initialConnect.join(QLatin1Char(',')))
                          .arg(vehicle->parameterManager()->parametersReady())
                          .arg(vehicle->vehicleLinkManager()->communicationLost())};
    const QStringList commands = vehicle->pendingMavCommands();
    for (const QString& command : commands) {
        lines.append(QStringLiteral("%1 pending command: %2").arg(name, command));
    }
    return lines;
}

QString UnitTest::failureContextSummary() const
{
    QStringList lines;

    if (!qgcApp()) {
        lines.append(QStringLiteral("QGC application instance is not available"));
        return lines.join('\n');
    }

    MultiVehicleManager* vehicleManager = MultiVehicleManager::instance();
    QmlObjectListModel* vehicles = vehicleManager ? vehicleManager->vehicles() : nullptr;
    const int vehicleCount = vehicles ? vehicles->count() : 0;
    const Vehicle* const activeVehicle = vehicleManager ? vehicleManager->activeVehicle() : nullptr;

    lines.append(QStringLiteral("MultiVehicleManager: vehicles=%1 activeVehicle=%2").arg(vehicleCount).arg(activeVehicle ? QStringLiteral("present") : QStringLiteral("null")));
    for (int i = 0; i < vehicleCount; ++i) {
        lines.append(_vehicleContext(vehicles->value<Vehicle*>(i), activeVehicle));
    }

    LinkManager* linkManager = LinkManager::instance();
    const QList<SharedLinkInterfacePtr> links = linkManager ? linkManager->links() : QList<SharedLinkInterfacePtr>();
    lines.append(QStringLiteral("LinkManager: links=%1").arg(links.count()));
    for (const SharedLinkInterfacePtr& link : links) {
        const SharedLinkConfigurationPtr config = link->linkConfiguration();
        lines.append(QStringLiteral("Link %1: connected=%2").arg(config ? config->name() : QStringLiteral("(no configuration)")).arg(link->isConnected()));
    }

    return lines.join('\n');
}

void UnitTest::_resetTestState()
{
    _unitTestRun = true;
    _initCalled = false;
    _cleanupCalled = false;
}

bool UnitTest::fileCompare(const QString& file1, const QString& file2)
{
    QFile f1(file1);
    QFile f2(file2);

    if (!f1.open(QIODevice::ReadOnly)) {
        qCWarning(UnitTestLog) << "fileCompare: cannot open file1:" << f1.errorString();
        return false;
    }
    if (!f2.open(QIODevice::ReadOnly)) {
        qCWarning(UnitTestLog) << "fileCompare: cannot open file2:" << f2.errorString();
        return false;
    }

    const qint64 size1 = f1.size();
    const qint64 size2 = f2.size();
    if (size1 != size2) {
        qCWarning(UnitTestLog) << "fileCompare: sizes differ -" << size1 << "vs" << size2;
        return false;
    }

    if (size1 == 0) {
        return true;
    }

    // Memory-map both files for zero-copy comparison
    const uchar* m1 = f1.map(0, size1);
    const uchar* m2 = f2.map(0, size2);

    if (m1 && m2) {
        if (std::memcmp(m1, m2, static_cast<size_t>(size1)) == 0) {
            return true;
        }
        // Find exact mismatch position for diagnostics
        for (qint64 i = 0; i < size1; ++i) {
            if (m1[i] != m2[i]) {
                qCWarning(UnitTestLog) << "fileCompare: mismatch at offset" << i << "- got" << static_cast<int>(m1[i]) << "expected" << static_cast<int>(m2[i]);
                return false;
            }
        }
        return false;
    }

    // Fallback to buffered read if mapping fails (e.g. special filesystems)
    qint64 offset = 0;
    while (!f1.atEnd()) {
        const QByteArray buf1 = f1.read(kFileCompareBufferSize);
        const QByteArray buf2 = f2.read(kFileCompareBufferSize);
        if (buf1 != buf2) {
            for (int i = 0; i < buf1.size() && i < buf2.size(); ++i) {
                if (buf1[i] != buf2[i]) {
                    qCWarning(UnitTestLog) << "fileCompare: mismatch at offset" << (offset + i) << "- got" << static_cast<int>(buf1[i]) << "expected" << static_cast<int>(buf2[i]);
                    return false;
                }
            }
            return false;
        }
        offset += buf1.size();
    }

    return true;
}
