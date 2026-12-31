#include "UnitTestList.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QMutexLocker>
#include <QtCore/QRandomGenerator>
#include <QtCore/QSet>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QUuid>
#include <QtQuickControls2/QQuickStyle>

#include "LogManager.h"
#include "QGCApplication.h"
#include "QGCLoggingCategory.h"
#include "QGCLoggingCategoryManager.h"
#include "TestEnvironment.h"
#include "UnitTestLabels.h"
#include "UnitTestTileGenerator.h"
#include "qgc_version.h"

QGC_LOGGING_CATEGORY(UnitTestListLog, "Test.UnitTestList")

// ============================================================================
// Startup Warnings
// ============================================================================
// Each test function checks its own log messages. What the application logs before the first one is checked here.

namespace {

const auto kProcessStart = std::chrono::steady_clock::now();
std::atomic<QtMessageHandler> s_previousHandler{nullptr};
std::atomic<bool> s_capturingStartup{false};
QBasicMutex s_startupWarningsMutex;
Q_GLOBAL_STATIC(QStringList, s_startupWarnings)

/// The language of the machine need not have translations
bool isExpectedStartupWarning(const QMessageLogContext& context, const QString& message)
{
    static constexpr std::array kPrefixes{
        QLatin1StringView("Qt lib localization for"),
        QLatin1StringView("Error loading source localization for"),
        QLatin1StringView("Error loading json localization for"),
    };
    return (QLatin1StringView(context.category) == QLatin1StringView("API.QGCApplication")) &&
        std::ranges::any_of(kPrefixes, [&message](QLatin1StringView prefix) { return message.startsWith(prefix); });
}

constexpr QLatin1StringView kFunctionSeparator("::");

/// The suite of a test given as suite, suite::function or suite::function:row
QString suiteName(const QString& test)
{
    return test.section(kFunctionSeparator, 0, 0);
}

/// The functions and data rows selected in @a suite, none for the whole suite
QStringList selectedFunctions(const QStringList& unitTests, const QString& suite)
{
    QStringList functions;
    for (const QString& test : unitTests) {
        if (test == suite) {
            return {};
        }
        if (suiteName(test) == suite) {
            functions.append(test.section(kFunctionSeparator, 1));
        }
    }
    return functions;
}

/// Stays below the handlers installed later, so it only passes messages on once startup is over. Called on any thread
void startupCaptureHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    if (s_capturingStartup.load(std::memory_order_relaxed) && ((type == QtWarningMsg) || (type == QtCriticalMsg)) && !isExpectedStartupWarning(context, message)) {
        const QMutexLocker locker(&s_startupWarningsMutex);
        if (!s_startupWarnings.isDestroyed()) {
            const QLatin1StringView level = (type == QtWarningMsg) ? QLatin1StringView("warning") : QLatin1StringView("critical");
            s_startupWarnings->append(QStringLiteral("  [%1][%2] %3").arg(level, QLatin1StringView(context.category), message));
        }
    }

    const QtMessageHandler handler = s_previousHandler.load(std::memory_order_acquire);
    if (handler) {
        handler(type, context, message);
    }
}

void startStartupCapture()
{
    // A test may call setupProcess() again
    static bool started = false;
    if (started) {
        return;
    }
    started = true;
    s_capturingStartup.store(true, std::memory_order_relaxed);
    s_previousHandler.store(qInstallMessageHandler(startupCaptureHandler), std::memory_order_release);
}

/// Ends the capture and reports what it caught as Qt Test does a failure, which CTest and the CI reports look for
/// @return true if there was nothing to report
bool finishStartupCapture()
{
    s_capturingStartup.store(false, std::memory_order_relaxed);
    const QMutexLocker locker(&s_startupWarningsMutex);
    if (s_startupWarnings->isEmpty()) {
        return true;
    }
    (void) std::fprintf(stdout, "FAIL!  : Startup Unexpected log messages before the first test:\n%s\n", qPrintable(s_startupWarnings->join(QLatin1Char('\n'))));
    (void) std::fflush(stdout);
    return false;
}

}  // namespace

// ============================================================================
// Test Execution Functions
// ============================================================================

namespace QGCUnitTest {

int runTests(const QStringList& unitTests, int iterations, const QString& outputFile, const QStringList& labelFilter, TestShard shard)
{
    const QStringList invalid = validateTestNames(unitTests);
    if (!invalid.isEmpty()) {
        qCWarning(UnitTestListLog) << "Unknown test(s):" << invalid.join(", ");
        const QString suite = suiteName(invalid.first());
        const QStringList functions = UnitTestRunner::testFunctionNames(suite);
        if (functions.isEmpty()) {
            qCWarning(UnitTestListLog) << "Available tests:" << UnitTestRunner::registeredTests().join(", ");
        } else {
            qCWarning(UnitTestListLog) << "Functions of" << suite << ":" << functions.join(", ");
        }
        return EXIT_FAILURE;
    }

    QStringList testsToRun = selectedTestNames(unitTests, labelFilter);
    if (testsToRun.isEmpty()) {
        qCWarning(UnitTestListLog) << "No tests match the labels" << labelFilter.join(", ");
        return EXIT_FAILURE;
    }

    const QString order = qEnvironmentVariable("QGC_TEST_ORDER");
    if (order == QStringLiteral("reverse")) {
        std::ranges::reverse(testsToRun);
    } else if (!order.isEmpty()) {
        bool valid = false;
        const quint32 seed = order.toUInt(&valid);
        if (!valid) {
            qCWarning(UnitTestListLog) << "QGC_TEST_ORDER must be reverse or an unsigned seed";
            return EXIT_FAILURE;
        }
        QRandomGenerator random(seed);
        for (qsizetype n = testsToRun.size(); n > 1; --n) {
            testsToRun.swapItemsAt(n - 1, random.bounded(static_cast<quint32>(n)));
        }
    }

    QFile timings;
    const QString directory = qEnvironmentVariable("QGC_TEST_TIMINGS");
    if (!directory.isEmpty()) {
        timings.setFileName(QDir(directory).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".jsonl")));
        if (!QDir().mkpath(directory) || !timings.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            qCWarning(UnitTestListLog) << "Cannot create timing file in" << directory << timings.errorString();
            return EXIT_FAILURE;
        }
        const auto startup = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - kProcessStart);
        const QByteArray line = "{\"startupMs\":" + QByteArray::number(static_cast<qint64>(startup.count())) + "}\n";
        if (timings.write(line) != line.size() || !timings.flush()) {
            qCWarning(UnitTestListLog) << "Cannot write timing file" << timings.errorString();
            return EXIT_FAILURE;
        }
    }

    // Serve synthetic tiles on tile cache misses so no test ever hits the network.
    UnitTestTileGenerator::install();
    if (qgcApp()) {
        UnitTestTileGenerator::initMapEngine();
        // As QGCApplication does before it loads the UI. Only possible before the first import of the controls.
        QQuickStyle::setStyle(QStringLiteral("Basic"));
    }

    iterations = qMax(1, iterations);
    int result = finishStartupCapture() ? EXIT_SUCCESS : EXIT_FAILURE;

    for (int i = 0; i < iterations; ++i) {
        int failures = 0;

        QStringList replay;
        if (shard.count > 0) {
            replay.append(QStringLiteral("--unittest-shard:%1/%2").arg(shard.index).arg(shard.count));
        }
        for (const QString& test : testsToRun) {
            const QStringList functions = selectedFunctions(unitTests, test);
            if (functions.isEmpty()) {
                replay.append(QStringLiteral("--unittest:") + test);
            } else {
                for (const QString& function : functions) {
                    replay.append(QStringLiteral("\"--unittest:%1::%2\"").arg(test, function));
                }
            }
            const int testFailures = UnitTestRunner::run(test, outputFile, shard, functions, timings.isOpen() ? &timings : nullptr);
            if (timings.isOpen() && !timings.flush()) {
                qCWarning(UnitTestListLog) << "Cannot flush timing file" << timings.errorString();
                result = EXIT_FAILURE;
            }
            failures += testFailures;
            if (testFailures != 0) {
                if (!order.isEmpty()) {
                    (void) std::fprintf(stdout, "QGC_TEST_ORDER=%s, replay in the order shown with QGC_TEST_ORDER unset\n", qPrintable(order));
                }
                (void) std::fprintf(stdout, "Rerun \"%s\" %s --allow-multiple\n", qPrintable(QCoreApplication::applicationFilePath()), qPrintable(replay.join(' ')));
                (void) std::fflush(stdout);
            }
        }

        if (failures == 0) {
            if (iterations > 1) {
                qCDebug(UnitTestListLog).noquote() << QString("ALL TESTS PASSED (iteration %1/%2)").arg(i + 1).arg(iterations);
            } else {
                qCDebug(UnitTestListLog) << "ALL TESTS PASSED";
            }
        } else {
            qCWarning(UnitTestListLog) << failures << "TESTS FAILED!";
            result = EXIT_FAILURE;
            break;
        }
    }

    // Stop the tile cache worker while the app still exists: its database teardown
    // cannot run after QApplication destruction.
    if (qgcApp()) {
        UnitTestTileGenerator::shutdownMapEngine();
    }

    return result;
}

void setupProcess(const QGCCommandLineParser::CommandLineParseResult& args)
{
    if (!args.runningUnitTests && !args.listTests) {
        return;
    }
    if (args.runningUnitTests) {
        TestEnvironment::apply();
        startStartupCapture();
    }

    // What a test that crashes leaves behind must not end up among the user's own files
    QStandardPaths::setTestModeEnabled(true);
    const QString settingsLocation = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsLocation);
    // On Windows, QDir::mkpath() can fail when another test process creates a missing parent at the same time. With
    // this folder in place, QSettings only has to add the organization's.
    (void) QDir().mkpath(settingsLocation);
    // On macOS this also moves a temporary folder below the home folder, to a path that does not exist
    (void) QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::TempLocation));

    if (!args.onscreen) {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
            (void) qputenv("QT_QPA_PLATFORM", "offscreen");
        }
        // Tests make their own key events. Each process would connect to the desktop's input method, which takes one at
        // a time.
        (void) qputenv("QT_IM_MODULES", "none");
        (void) qputenv("QT_IM_MODULE", "none");
    }
}

bool canRunLightweight(const QGCCommandLineParser::CommandLineParseResult& args)
{
    if (args.listTests) {
        return true;
    }
    return args.runningUnitTests && !args.simpleBootTest && !args.onscreen && !args.unitTests.isEmpty() &&
        std::ranges::all_of(args.unitTests, UnitTestRunner::isLightweightTest, suiteName);
}

int runLightweightTests(int& argc, char* argv[], const QGCCommandLineParser::CommandLineParseResult& args)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QGC_ORG_NAME);
    QCoreApplication::setOrganizationDomain(QGC_ORG_DOMAIN);
    QCoreApplication::setApplicationName(QGCApplication::testRunName(args.listTests ? QString() : args.unitTests.first()));
    QSettings::setDefaultFormat(QSettings::IniFormat);

    QGCLoggingCategoryManager::init();
    QGCLoggingCategoryManager::instance()->installFilter(args.loggingOptions.value_or(QString()));
    LogManager::installHandler(args.logOutput);
    LogManager::applyEnvironmentLogLevel();
    const int result = handleTestOptions(args);
    QGCApplication::removeTestRunData();
    delete LogManager::instance();
    return result;
}

QStringList registeredTestNames(const QStringList& labelFilter)
{
    return UnitTestRunner::registeredTests(labelFilter);
}

QStringList selectedTestNames(const QStringList& unitTests, const QStringList& labelFilter)
{
    if (!unitTests.isEmpty()) {
        QStringList suites;
        for (const QString& test : unitTests) {
            suites.append(suiteName(test));
        }
        (void) suites.removeDuplicates();
        return suites;
    }
    const QStringList standalone = UnitTestRunner::standaloneTests();
    QStringList names = registeredTestNames(labelFilter);
    (void) names.removeIf([&standalone](const QString& name) { return standalone.contains(name); });
    return names;
}

QStringList validateTestNames(const QStringList& testNames)
{
    const QStringList registered = UnitTestRunner::registeredTests();

    // Use QSet for O(1) lookup instead of O(n) QStringList::contains()
    const QSet<QString> registeredSet(registered.cbegin(), registered.cend());

    QStringList invalid;
    invalid.reserve(testNames.size());

    for (const QString& name : testNames) {
        const QString function = name.section(kFunctionSeparator, 1).section(QLatin1Char(':'), 0, 0);
        const bool wholeSuite = !name.contains(kFunctionSeparator);
        if (!registeredSet.contains(suiteName(name)) || (!wholeSuite && !UnitTestRunner::testFunctionNames(suiteName(name)).contains(function))) {
            invalid.append(name);
        }
    }

    return invalid;
}

int handleTestOptions(const QGCCommandLineParser::CommandLineParseResult& args)
{
    // Parse label filter if provided
    QStringList labelFilter;
    if (args.labelFilter.has_value() && !args.labelFilter->isEmpty()) {
        const QStringList available = availableLabels();
        QStringList invalidLabels;
        const QStringList requestedLabels = args.labelFilter->split(',', Qt::SkipEmptyParts);
        for (const QString& requested : requestedLabels) {
            const QString label = requested.trimmed();
            (available.contains(label, Qt::CaseInsensitive) ? labelFilter : invalidLabels).append(label);
        }
        if (!invalidLabels.isEmpty() || labelFilter.isEmpty()) {
            qCWarning(UnitTestListLog) << "Invalid label(s):" << (invalidLabels.isEmpty() ? *args.labelFilter : invalidLabels.join(", "));
            qCWarning(UnitTestListLog) << "Available labels:" << available.join(", ");
            return EXIT_FAILURE;
        }
    }

    // Handle --list-tests
    if (args.listTests) {
        const QStringList tests = registeredTestNames(labelFilter);
        const QString filterDesc = !labelFilter.isEmpty() ? QString(" matching [%1]").arg(labelFilter.join(", ")) : QString();

        qCInfo(UnitTestListLog).noquote() << QString("Available unit tests%1: %2").arg(filterDesc).arg(tests.count());

        for (const QString& test : tests) {
            qInfo().noquote() << "  " << test;
        }

        qCInfo(UnitTestListLog).noquote() << QString("\nAvailable labels: %1").arg(availableLabels().join(", "));

        return 0;
    }

    // Handle --unittest
    if (args.runningUnitTests) {
        // expectAppMessage() matches against this log
        QGCLoggingCategoryManager::instance()->setCategoryEnabled(QStringLiteral("API.QGCApplication.AppMessage"), true);

        // Count tests that will run
        const int testCount = selectedTestNames(args.unitTests, labelFilter).count();

        const QString filterDesc = !labelFilter.isEmpty() ? QString(" [%1]").arg(labelFilter.join(", ")) : QString();

        qCInfo(UnitTestListLog).noquote() << QString("Running %1 unit test(s)%2...").arg(testCount).arg(filterDesc);

        QElapsedTimer timer;
        timer.start();

        // clang-format off
        const int stressIterations = args.stressUnitTests
                                         ? static_cast<int>(args.stressUnitTestsCount > 0 ? args.stressUnitTestsCount : kStressIterations)
                                         : 1;
        // clang-format on

        const TestShard shard{args.unitTestShardIndex, args.unitTestShardCount};
        const int exitCode = runTests(args.unitTests, stressIterations, args.unitTestOutput.value_or(QString()), labelFilter, shard);

        const qint64 elapsed = timer.elapsed();
        if (exitCode == EXIT_SUCCESS) {
            qCInfo(UnitTestListLog).noquote() << QString("All %1 test(s) passed in %2 ms").arg(testCount).arg(elapsed);
        } else {
            qCWarning(UnitTestListLog).noquote() << QString("Unit tests failed (ran in %1 ms)").arg(elapsed);
        }
        return exitCode;
    }

    return 0;
}

}  // namespace QGCUnitTest
