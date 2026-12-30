#include <cstdio>
#include <cstdlib>

#include "LogManager.h"
#include "Platform.h"
#include "QGCApplication.h"
#include "QGCCommandLineParser.h"
#include "UnitTestList.h"
#include "VideoBackend.h"

// Starts as the application does (src/main.cc), so the suites run in the same environment
int main(int argc, char* argv[])
{
    const auto args = QGCCommandLineParser::parse(argc, argv, QGCCommandLineParser::Program::UnitTests);
    if (const auto exitCode = QGCCommandLineParser::handleParseResult(args)) {
        return *exitCode;
    }
    if (!args.listTests && !args.runningUnitTests) {
        (void) std::fputs("Nothing to run, use --unittest or --list-tests\n", stderr);
        return EXIT_FAILURE;
    }

    QGCUnitTest::setupProcess(args);

    if (const auto exitCode = Platform::initialize(argc, argv, args)) {
        return *exitCode;
    }
    // Both must come before Qt starts
    VideoBackend::instance().configureQtGraphics(args.useSwRast);
    VideoBackend::configureQtMultimedia();

    if (QGCUnitTest::canRunLightweight(args)) {
        return QGCUnitTest::runLightweightTests(argc, argv, args);
    }

    QGCApplication app(argc, argv, args);

    LogManager::installHandler(args.logOutput);

    Platform::setupPostApp();

    app.init();

    // Apply after installFilter() (called during app.init) so rules aren't overwritten.
    LogManager::applyEnvironmentLogLevel();

    const int exitCode = QGCUnitTest::handleTestOptions(args);

    app.shutdown();

    // Destroy LogManager while Qt is still fully functional (before static destruction).
    delete LogManager::instance();

    return exitCode;
}
