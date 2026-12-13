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
/// @param unitTests List of test names to run (empty = run all matching labelFilter)
/// @param iterations Number of times to run tests (1 = normal, >1 = stress testing)
/// @param outputFile Optional output file for JUnit XML results (empty = console only)
/// @param labelFilter Optional label filter (empty = run all matching tests)
/// @param shard Optional shard of each test's functions to run (default = all functions)
/// @return 0 on success, negative number indicating failure count
int runTests(const QStringList& unitTests = QStringList(), int iterations = 1, const QString& outputFile = QString(), TestLabels labelFilter = TestLabels(), TestShard shard = {});

/// Returns list of all registered test names
QStringList registeredTestNames();

/// Returns list of registered test names matching label filter
QStringList registeredTestNames(TestLabels labelFilter);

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
