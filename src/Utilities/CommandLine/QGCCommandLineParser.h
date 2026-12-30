#pragma once

#include <optional>
#include <utility>

#include <QtCore/QCommandLineParser>
#include <QtCore/QStringList>

namespace QGCCommandLineParser {

enum class Program
{
    Application,
    UnitTests
};

/// @brief Result of parsing command-line arguments
///
/// Contains all parsed options and status information.
/// All fields are always present for ABI stability, but test-related
/// command-line options are only available in QGC_UNITTEST_BUILD.
struct CommandLineParseResult
{
    enum class Status
    {
        Ok,
        Error,
        VersionRequested,
        HelpRequested
    } statusCode = Status::Ok;

    std::unique_ptr<QCommandLineParser> parser;

    std::optional<QString> errorString;
    QString helpText;
    QString versionText;

    QStringList positional;
    QStringList unknownOptions;

    // --- Core options ---
    std::optional<quint32> systemId;
    bool clearSettingsOptions = false;
    bool clearCache = false;
    std::optional<QString> loggingOptions;
    bool logOutput = false;
    bool simpleBootTest = false;

    // --- Test options (command-line parsing only in QGC_UNITTEST_BUILD) ---
    bool runningUnitTests = false;
    QStringList unitTests;
    bool stressUnitTests = false;
    uint stressUnitTestsCount = 0;
    std::optional<QString> unitTestOutput;  ///< Output file for test results (JUnit XML)
    uint unitTestShardIndex = 0;            ///< 1-based shard of the test's functions to run (0 = all functions)
    uint unitTestShardCount = 0;            ///< Number of shards the test's functions are split into
    std::optional<QString> labelFilter;     ///< Filter tests by label (comma-separated)
    bool listTests = false;                 ///< List available tests and exit
    bool onscreen = false;                  ///< Show test windows on screen (skip offscreen override)

    // --- Desktop options (not on Android/iOS) ---
    bool fakeMobile = false;
    bool allowMultiple = false;

    // --- Graphics options ---
    bool useSwRast = false;            ///< Windows/macOS: Force software rendering
    bool quietWindowsAsserts = false;  ///< Windows only: Disable assert dialogs
};

/// @brief Parse command-line arguments (requires existing QCoreApplication)
/// @return Parsed result with status and option values
/// @note Prefer using parse() which manages the QCoreApplication lifecycle
CommandLineParseResult parseCommandLine(Program program = Program::Application);

/// Parse explicit arguments, including the executable name, without changing application metadata.
CommandLineParseResult parseCommandLine(const QStringList& arguments, Program program);

/// @brief Parse command-line arguments with automatic QCoreApplication management
/// @param argc Argument count from main()
/// @param argv Argument values from main()
/// @param program Executable whose options to show in help
/// @return Parsed result with status and option values
/// @note Creates a temporary QCoreApplication internally for parsing
CommandLineParseResult parse(int argc, char* argv[], Program program = Program::Application);

/// @brief Handle early exit conditions (help, version, error)
/// @param result The parse result to check
/// @return Exit code if main() should return immediately, std::nullopt to continue
std::optional<int> handleParseResult(const CommandLineParseResult& result);

/// @brief Application execution mode
enum class AppMode
{
    Gui,       ///< Normal GUI application
    BootTest,  ///< Initialize and exit (for CI validation)
#ifdef QGC_UNITTEST_BUILD
    Test,      ///< Run unit tests
    ListTests  ///< List available tests and exit
#endif
};

/// @brief Determine the application mode from parsed arguments
/// @param args Parsed command line arguments
/// @return The mode the application should run in
AppMode determineAppMode(const CommandLineParseResult& args);

/// @brief Validate a --system-id value
/// @return The MAVLink system id (1-4294967295), or std::nullopt if the value is invalid
std::optional<quint32> parseSystemId(const QString& value);

/// @brief Validate a --unittest-shard value of the form <index>/<count>
/// @return The 1-based shard index and shard count, or std::nullopt unless 1 <= index <= count
std::optional<std::pair<uint, uint>> parseUnitTestShard(const QString& value);

#ifdef QGC_UNITTEST_BUILD
QStringList normalizeArgs(const QStringList& args);

/// @brief Developer helper: Override argc/argv for debugging specific tests.
///
/// To use: set enabled=true in the implementation, modify the arguments,
/// and rebuild. This allows quick iteration on specific tests without
/// typing the full command line.
void overrideCommandLine(int& argc, char**& argv);
#endif

}  // namespace QGCCommandLineParser
