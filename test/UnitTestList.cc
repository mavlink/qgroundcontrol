#include "UnitTestList.h"

#include <algorithm>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QSet>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtGui/QGuiApplication>

#include "AppMessages.h"
#include "LogManager.h"
#include "QGCApplication.h"
#include "QGCLoggingCategory.h"
#include "QGCLoggingCategoryManager.h"
#include "UnitTestTileGenerator.h"
#include "qgc_version.h"

QGC_LOGGING_CATEGORY(UnitTestListLog, "Test.UnitTestList")

// ============================================================================
// Test Execution Functions
// ============================================================================

namespace QGCUnitTest {

int runTests(const QStringList& unitTests, int iterations, const QString& outputFile, TestLabels labelFilter, TestShard shard)
{
    // Serve synthetic tiles on tile cache misses so no test ever hits the network
    UnitTestTileGenerator::install();

    // Determine which tests to run
    QStringList testsToRun;
    if (unitTests.isEmpty()) {
        // No specific tests - run all matching the label filter
        testsToRun = registeredTestNames(labelFilter);
    } else {
        // Validate requested test names
        const QStringList invalid = validateTestNames(unitTests);
        if (!invalid.isEmpty()) {
            qCWarning(UnitTestListLog) << "Unknown test(s):" << invalid.join(", ");
            qCWarning(UnitTestListLog) << "Available tests:" << UnitTest::registeredTests().join(", ");
            return -static_cast<int>(invalid.size());
        }
        testsToRun = unitTests;
    }

    if (testsToRun.isEmpty()) {
        qCWarning(UnitTestListLog) << "No tests to run";
        return 0;
    }

    // Started only after the early returns above: the worker thread must be shut down
    // before returning (see shutdownMapEngine below), so don't start it until the run
    // is definitely happening.
    const bool fullApp = qobject_cast<QGuiApplication*>(QCoreApplication::instance()) != nullptr;
    if (fullApp) {
        UnitTestTileGenerator::initMapEngine();
    }

    iterations = qMax(1, iterations);
    int result = 0;

    for (int i = 0; i < iterations; ++i) {
        int failures = 0;

        for (const QString& test : testsToRun) {
            failures += UnitTest::run(test, outputFile, labelFilter, shard);
        }

        if (failures == 0) {
            if (iterations > 1) {
                qCDebug(UnitTestListLog).noquote() << QString("ALL TESTS PASSED (iteration %1/%2)").arg(i + 1).arg(iterations);
            } else {
                qCDebug(UnitTestListLog) << "ALL TESTS PASSED";
            }
        } else {
            qCWarning(UnitTestListLog) << failures << "TESTS FAILED!";
            result = -failures;
            break;
        }
    }

    // Stop the tile cache worker while the app still exists: its database teardown
    // cannot run after QApplication destruction.
    if (fullApp) {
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
        QGC::setRunningUnitTests();
    }

    // What a test that crashes leaves behind must not end up among the user's own files
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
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
    return args.runningUnitTests && !args.listTests && !args.simpleBootTest && !args.onscreen && !args.unitTests.isEmpty() &&
        std::ranges::all_of(args.unitTests, UnitTest::isLightweightTest);
}

int runLightweightTests(int& argc, char* argv[], const QGCCommandLineParser::CommandLineParseResult& args)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QGC_ORG_NAME);
    QCoreApplication::setOrganizationDomain(QGC_ORG_DOMAIN);
    QCoreApplication::setApplicationName(QGCApplication::testRunName(args.unitTests.first()));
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

QStringList registeredTestNames()
{
    return UnitTest::registeredTests();
}

QStringList registeredTestNames(TestLabels labelFilter)
{
    return UnitTest::registeredTests(labelFilter);
}

int registeredTestCount()
{
    return UnitTest::testCount();
}

bool isTestRegistered(const QString& testName)
{
    return UnitTest::registeredTests().contains(testName);
}

QStringList validateTestNames(const QStringList& testNames)
{
    const QStringList registered = UnitTest::registeredTests();

    // Use QSet for O(1) lookup instead of O(n) QStringList::contains()
    const QSet<QString> registeredSet(registered.cbegin(), registered.cend());

    QStringList invalid;
    invalid.reserve(testNames.size());

    for (const QString& name : testNames) {
        if (!registeredSet.contains(name)) {
            invalid.append(name);
        }
    }

    return invalid;
}

int handleTestOptions(const QGCCommandLineParser::CommandLineParseResult& args)
{
    // Parse label filter if provided
    TestLabels labelFilter;
    if (args.labelFilter.has_value() && !args.labelFilter->isEmpty()) {
        const QStringList requestedLabels = args.labelFilter->split(',', Qt::SkipEmptyParts);
        QStringList invalidLabels;
        invalidLabels.reserve(requestedLabels.size());
        for (const QString& labelName : requestedLabels) {
            if (labelFromString(labelName) == TestLabel::None) {
                invalidLabels.append(labelName.trimmed());
            }
        }
        if (!invalidLabels.isEmpty()) {
            qCWarning(UnitTestListLog) << "Invalid label(s):" << invalidLabels.join(", ");
            qCWarning(UnitTestListLog) << "Available labels:" << availableLabelNames().join(", ");
            return -1;
        }

        labelFilter = parseLabels(args.labelFilter.value());
        if (labelFilter == TestLabels()) {
            qCWarning(UnitTestListLog) << "Invalid label filter:" << args.labelFilter.value();
            qCWarning(UnitTestListLog) << "Available labels:" << availableLabelNames().join(", ");
            return -1;
        }
    }

    // Handle --list-tests
    if (args.listTests) {
        const QStringList tests = registeredTestNames(labelFilter);
        const QString filterDesc = labelFilter != TestLabels() ? QString(" matching %1").arg(labelsToString(labelFilter)) : QString();

        qCInfo(UnitTestListLog).noquote() << QString("Available unit tests%1: %2").arg(filterDesc).arg(tests.count());

        for (const QString& test : tests) {
            qInfo().noquote() << "  " << test;
        }

        qCInfo(UnitTestListLog).noquote() << QString("\nAvailable labels: %1").arg(availableLabelNames().join(", "));

        return 0;
    }

    // Handle --unittest
    if (args.runningUnitTests) {
        // Count tests that will run
        const QStringList testsToRun = args.unitTests.isEmpty() ? registeredTestNames(labelFilter) : args.unitTests;
        const int testCount = testsToRun.count();

        const QString filterDesc = labelFilter != TestLabels() ? QString(" %1").arg(labelsToString(labelFilter)) : QString();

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
        if (exitCode == 0) {
            qCInfo(UnitTestListLog).noquote() << QString("All %1 test(s) passed in %2 ms").arg(testCount).arg(elapsed);
        } else {
            qCWarning(UnitTestListLog).noquote() << QString("%1 test(s) failed (ran in %2 ms)").arg(-exitCode).arg(elapsed);
        }
        return exitCode;
    }

    return 0;
}

}  // namespace QGCUnitTest
