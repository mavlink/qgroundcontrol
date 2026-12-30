#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>

#include "UnitTestBase.h"

/// Selects every count-th test function of a test class, starting at the 1-based index, so one
/// class can be split across processes. A count of 0 selects all test functions.
struct TestShard
{
    uint index = 0;
    uint count = 0;
};

/// Lists and runs the tests that UT_REGISTER_TEST registered. Apart from UnitTest.h, which every test includes.
namespace UnitTestRunner {

/// Runs one registered test
/// @param testName Its registered name
/// @param outputFile Optional output file path for JUnit XML results
/// @param shard If set, only run this shard of the test's functions
/// @param functions If not empty, only run these functions, or data rows as function:row
/// @param timings Optional JSON Lines stream shared by all suites in the process
/// @return Number of test failures (0 = all passed)
int run(QStringView testName, const QString& outputFile = QString(), TestShard shard = {}, const QStringList& functions = {}, QIODevice* timings = nullptr);

/// Returns the functions QTest would run for the test class of @a metaObject, in declaration order, limited to
/// @a shard when set
QStringList testFunctionNames(const QMetaObject& metaObject, TestShard shard = {});

/// Returns the functions of a registered test, none if it is not registered
QStringList testFunctionNames(QStringView testName);

/// Returns the JUnit XML path for one test class: @a outputFile with the class name, and the shard
/// index when sharded, inserted before ".xml" so classes and parallel shards never share a file
QString testOutputFileName(const QString& outputFile, const QString& testName, TestShard shard = {});

/// Returns the three slowest of @a times that took a second or more with their times, slowest first
QString slowestFunctions(QList<UnitTestBase::FunctionTime> times);

/// Returns the names of the registered tests, limited to those with any of the labels when there are some
QStringList registeredTests(const QStringList& labelFilter = {});

/// Registered tests that only run when named
QStringList standaloneTests();

/// True if @a testName is registered, and needs only QCoreApplication
bool isLightweightTest(QStringView testName);

}  // namespace UnitTestRunner
