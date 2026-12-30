#include <cstdio>
#include <cstdlib>

#include "LogManager.h"
#include "Platform.h"
#include "QGCApplication.h"
#include "QGCCommandLineParser.h"
#include "QGCLoggingCategory.h"
#include "VideoBackend.h"

QGC_LOGGING_CATEGORY_ON(MainLog, "Main")

int main(int argc, char* argv[])
{
    // --- Parse command line arguments ---
    const auto args = QGCCommandLineParser::parse(argc, argv);
    if (const auto exitCode = QGCCommandLineParser::handleParseResult(args)) {
        return *exitCode;
    }

    // The command line parser is shared with the test program
    if (args.listTests || args.runningUnitTests) {
        (void) std::fputs("The application has no unit tests, run QGCUnitTests instead\n", stderr);
        return EXIT_FAILURE;
    }

    // --- Platform initialization ---
    if (const auto exitCode = Platform::initialize(argc, argv, args)) {
        return *exitCode;
    }
    // Both must come before Qt starts
    VideoBackend::instance().configureQtGraphics(args.useSwRast);
    VideoBackend::configureQtMultimedia();

    QGCApplication app(argc, argv, args);

    LogManager::installHandler(args.logOutput);

    Platform::setupPostApp();

    app.init();

    // Apply after installFilter() (called during app.init) so rules aren't overwritten.
    LogManager::applyEnvironmentLogLevel();

    // --- Run application ---
    const auto run = [&]() -> int {
        if (QGCCommandLineParser::determineAppMode(args) == QGCCommandLineParser::AppMode::BootTest) {
            if (!app.bootTestPassed()) {
                qCCritical(MainLog) << "Simple boot test failed";
                return EXIT_FAILURE;
            }
            qCInfo(MainLog) << "Simple boot test completed";
            return EXIT_SUCCESS;
        }
        qCInfo(MainLog) << "Starting application event loop";
        return app.exec();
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
