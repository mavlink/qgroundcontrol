#pragma once

#include <QtCore/QLoggingCategory>
#include <QtCore/QStringList>

#include "UnitTest.h"
#include "UnitTestEntryPoint.h"

Q_DECLARE_LOGGING_CATEGORY(UnitTestListLog)

namespace QGCUnitTest {

/// Number of iterations for stress testing
constexpr int kStressIterations = 20;

/// Runs registered unit tests
/// @param unitTests List of test names to run (empty = run all matching labelFilter, but for the standalone ones)
/// @param iterations Number of times to run tests (1 = normal, >1 = stress testing)
/// @param outputFile Optional output file for JUnit XML results (empty = console only)
/// @param labelFilter Optional label filter (empty = run all matching tests)
/// @param shard Optional shard of each test's functions to run (default = all functions)
/// @return EXIT_SUCCESS, or EXIT_FAILURE if a test failed, none was selected, or the application logged a warning while
/// starting
int runTests(const QStringList& unitTests = QStringList(), int iterations = 1, const QString& outputFile = QString(), const QStringList& labelFilter = {}, TestShard shard = {});

/// Returns the names of the registered tests, limited to those with any of the labels when there are some
QStringList registeredTestNames(const QStringList& labelFilter = {});

/// Returns the tests that runTests() runs for these arguments
QStringList selectedTestNames(const QStringList& unitTests, const QStringList& labelFilter);

/// Returns total number of registered tests
int registeredTestCount();

/// Checks if a test with the given name is registered
/// @param testName Test name to check (case-sensitive)
/// @return true if test is registered
bool isTestRegistered(const QString& testName);

/// Validates that all test names in the list are registered
/// @param testNames List of test names to validate
/// @return List of invalid test names (empty if all valid)
QStringList validateTestNames(const QStringList& testNames);

// The entry points called by main.cc are declared in UnitTestEntryPoint.h.

}  // namespace QGCUnitTest
