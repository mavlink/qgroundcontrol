#pragma once

#include <QtCore/QLoggingCategory>
#include <QtCore/QStringList>

#include "UnitTestEntryPoint.h"
#include "UnitTestRunner.h"

Q_DECLARE_LOGGING_CATEGORY(UnitTestListLog)

namespace QGCUnitTest {

/// Number of iterations for stress testing
constexpr int kStressIterations = 20;

/// Runs registered unit tests
/// @param unitTests Tests to run (empty = run all matching labelFilter, but for the standalone ones), each as suite,
/// suite::function or suite::function:row
/// @param iterations Number of times to run tests (1 = normal, >1 = stress testing)
/// @param outputFile Optional output file for JUnit XML results (empty = console only)
/// @param labelFilter Optional label filter (empty = run all matching tests)
/// @param shard Optional shard of each test's functions to run (default = all functions)
/// @return EXIT_SUCCESS, or EXIT_FAILURE if a test failed, none was selected, or the application logged a warning while
/// starting
int runTests(const QStringList& unitTests = QStringList(), int iterations = 1, const QString& outputFile = QString(), const QStringList& labelFilter = {}, TestShard shard = {});

/// Returns the names of the registered tests, limited to those with any of the labels when there are some
QStringList registeredTestNames(const QStringList& labelFilter = {});

/// Returns the names of the suites that runTests() runs for these arguments
QStringList selectedTestNames(const QStringList& unitTests, const QStringList& labelFilter);

/// Validates that the suite and the function of each test exist. Qt Test checks the data row, once it has made the rows.
/// @param testNames List of tests as for runTests()
/// @return List of invalid tests (empty if all valid)
QStringList validateTestNames(const QStringList& testNames);

// The entry points called by main.cc are declared in UnitTestEntryPoint.h.

}  // namespace QGCUnitTest
