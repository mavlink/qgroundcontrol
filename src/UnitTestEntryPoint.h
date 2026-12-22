#pragma once

#include "QGCCommandLineParser.h"

/// @file
/// @brief What the application calls in the unit test library (QGC_UNITTEST_BUILD)
///
/// Declared under src/ because application sources compile without test include paths.
/// test/UnitTestList.cc defines it.

namespace QGCUnitTest {

/// Sets a test run apart from the regular application and the desktop: its own settings and cache locations, no window
/// system, no input method. Does nothing unless args ask for tests. Call it before anything reads settings or paths.
void setupProcess(const QGCCommandLineParser::CommandLineParseResult& args);

/// Only explicitly named suites that all opt in can run without QGCApplication.
bool canRunLightweight(const QGCCommandLineParser::CommandLineParseResult& args);

/// Run the selected suites with a bare QCoreApplication.
int runLightweightTests(int& argc, char* argv[], const QGCCommandLineParser::CommandLineParseResult& args);

/// Handle all test-related command line options (--list-tests, --unittest, etc.)
/// @param args Parsed command line arguments
/// @return 0 on success, negative number indicating failure count
int handleTestOptions(const QGCCommandLineParser::CommandLineParseResult& args);

}  // namespace QGCUnitTest
