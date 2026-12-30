#include "LogManager.h"
#include "Platform.h"
#include "QGCApplication.h"
#include "QGCCommandLineParser.h"
#include "QGCLoggingCategory.h"
#include "VideoBackend.h"

#ifdef QGC_UNITTEST_BUILD
#include "UnitTestEntryPoint.h"
#endif

QGC_LOGGING_CATEGORY_ON(MainLog, "Main")

int main(int argc, char* argv[])
{
    // --- Parse command line arguments ---
    const auto args = QGCCommandLineParser::parse(argc, argv);
    if (const auto exitCode = QGCCommandLineParser::handleParseResult(args)) {
        return *exitCode;
    }

#ifdef QGC_UNITTEST_BUILD
    QGCUnitTest::setupProcess(args);
#endif

    // --- Platform initialization ---
    if (const auto exitCode = Platform::initialize(argc, argv, args)) {
        return *exitCode;
    }
    // Both must come before Qt starts
    VideoBackend::instance().configureQtGraphics(args.useSwRast);
    VideoBackend::configureQtMultimedia();

#ifdef QGC_UNITTEST_BUILD
    if (QGCUnitTest::canRunLightweight(args)) {
        return QGCUnitTest::runLightweightTests(argc, argv, args);
    }
#endif

    QGCApplication app(argc, argv, args);

    LogManager::installHandler(args.logOutput);

    Platform::setupPostApp();

    app.init();

    // Apply after installFilter() (called during app.init) so rules aren't overwritten.
    LogManager::applyEnvironmentLogLevel();

    // --- Run application or tests ---
    const auto run = [&]() -> int {
        using QGCCommandLineParser::AppMode;
        switch (QGCCommandLineParser::determineAppMode(args)) {
#ifdef QGC_UNITTEST_BUILD
        case AppMode::ListTests:
        case AppMode::Test:
            return QGCUnitTest::handleTestOptions(args);
#endif
        case AppMode::BootTest:
            if (!app.bootTestPassed()) {
                qCCritical(MainLog) << "Simple boot test failed";
                return EXIT_FAILURE;
            }
            qCInfo(MainLog) << "Simple boot test completed";
            return EXIT_SUCCESS;
        case AppMode::Gui:
            qCInfo(MainLog) << "Starting application event loop";
            return app.exec();
        }
        Q_UNREACHABLE();
    };

    const int exitCode = run();

    // --- Cleanup ---
    app.shutdown();

    qCInfo(MainLog) << "Exiting main";

    // Destroy LogManager while Qt is still fully functional (before static destruction).
    delete LogManager::instance();

#ifdef Q_OS_ANDROID
    Platform::skipStaticDestructorsAtExit(exitCode);
#endif

    return exitCode;
}
