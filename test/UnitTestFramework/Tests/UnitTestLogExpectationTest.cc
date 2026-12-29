#include "UnitTestLogExpectationTest.h"

#include <utility>

#include <QtCore/QRegularExpression>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(UnitTestLogExpectationTestLog, "Test.UnitTestLogExpectationTest")

void UnitTestLogExpectationTest::cleanup()
{
    UnitTest::cleanup();
    if (std::exchange(_logAfterCleanup, false)) {
        qCWarning(UnitTestLogExpectationTestLog) << "ignored after cleanup";
    }
}

// cleanupTestCase() fails the suite if only what the last function ignores counts, so this can't be the last one
void UnitTestLogExpectationTest::_testIgnoredMessageAfterCleanup()
{
    ignoreLogMessage("Test.UnitTestLogExpectationTest", QtWarningMsg, QRegularExpression(QStringLiteral("^ignored after cleanup$")));
    _logAfterCleanup = true;
}

void UnitTestLogExpectationTest::_testExpectVerifySingleMessage()
{
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("single expected log")));

    qCWarning(UnitTestLog) << "single expected log";

    verifyExpectedLogMessage();
}

void UnitTestLogExpectationTest::_testExpectVerifyCategoryScopedMessage()
{
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("category scoped expected log")));

    qCWarning(UnitTestLog) << "category scoped expected log";

    verifyExpectedLogMessage();
}

void UnitTestLogExpectationTest::_testExpectVerifyMultipleMessagesInOrder()
{
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("first expected log")));
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("second expected log")));

    qCWarning(UnitTestLog) << "first expected log";
    qCWarning(UnitTestLog) << "second expected log";

    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

void UnitTestLogExpectationTest::_testExpectVerifyDuplicatePatternMessages()
{
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("duplicate expected log")));
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("duplicate expected log")));

    qCWarning(UnitTestLog) << "duplicate expected log";
    qCWarning(UnitTestLog) << "duplicate expected log";

    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

void UnitTestLogExpectationTest::_testIgnoreLogMessagePersistentSuppression()
{
    // ignoreLogMessage is intentionally non-consuming: same pattern may recur.
    ignoreLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("ignore expected log.*")));

    qCWarning(UnitTestLog) << "ignore expected log 1";
    qCWarning(UnitTestLog) << "ignore expected log 2";
}

UT_REGISTER_TEST_LIGHTWEIGHT(UnitTestLogExpectationTest)
