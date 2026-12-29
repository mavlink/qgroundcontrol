#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <source_location>

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QStringView>
#include <QtTest/QTest>

#include "TestTimeout.h"

class QRegularExpression;
class QTemporaryDir;
class QSignalSpy;

/// @file
/// @brief The part of the test harness that needs no application: waits with diagnostics and strict checking of the
/// log. UnitTest (the application's harness) and PortableTest (standalone test executables) build on it.

Q_DECLARE_LOGGING_CATEGORY(UnitTestLog)

// ============================================================================
// Test Assertion Macros
// ============================================================================

/// Run a helper that verifies internally, then return if the test has failed. QVERIFY and QCOMPARE return only
/// from the function they are in, so a caller which would otherwise go on needs this. Leave the argument out to
/// check for failures in the statements before it.
/// Usage: QVERIFY_NO_FAILURE(_openPage(name));
#define QVERIFY_NO_FAILURE(...)           \
    do {                                  \
        __VA_ARGS__;                      \
        if (QTest::currentTestFailed()) { \
            return;                       \
        }                                 \
    } while (false)

/// Wait for a new emission: one that the spy already holds doesn't count
/// @param spy QSignalSpy to wait on
/// @param timeoutMs Timeout in milliseconds
#define QVERIFY_SIGNAL_WAIT(spy, timeoutMs)                                         \
    QVERIFY2(UnitTestBase::waitForSignal((spy), (timeoutMs), QStringLiteral(#spy)), \
             qPrintable(QString("Timeout waiting for signal after %1ms: %2").arg(timeoutMs).arg(QStringLiteral(#spy))))

/// Verify that the spy is empty and stays so until the timeout. Create or clear it before the operation, so that an
/// emission during the operation fails too.
/// @param spy QSignalSpy to monitor
/// @param timeoutMs Timeout in milliseconds
#define QVERIFY_NO_SIGNAL_WAIT(spy, timeoutMs) QVERIFY_SIGNAL_COUNT_STAYS(spy, 0, timeoutMs)

/// Verify that the spy holds exactly expectedCount emissions, and gets no more until the timeout
/// @param spy QSignalSpy to monitor
/// @param expectedCount Emissions since the spy was created or cleared
/// @param timeoutMs Timeout in milliseconds
#define QVERIFY_SIGNAL_COUNT_STAYS(spy, expectedCount, timeoutMs)                                       \
    QVERIFY2(UnitTestBase::signalCountStays((spy), (expectedCount), (timeoutMs), QStringLiteral(#spy)), \
             qPrintable(QString("Expected %1 emissions for %2ms, got %3: %4").arg(expectedCount).arg(timeoutMs).arg((spy).count()).arg(QStringLiteral(#spy))))

/// Wait until the spy holds at least expectedCount emissions, counting those it already holds
/// @param spy QSignalSpy to check
/// @param expectedCount Minimum signal count expected
/// @param timeoutMs Timeout in milliseconds
#define QVERIFY_SIGNAL_COUNT_WAIT(spy, expectedCount, timeoutMs)                                          \
    QVERIFY2(UnitTestBase::waitForSignalCount((spy), (expectedCount), (timeoutMs), QStringLiteral(#spy)), \
             qPrintable(QString("Timeout waiting for signal count %1 after %2ms: %3").arg(expectedCount).arg(timeoutMs).arg(QStringLiteral(#spy))))

/// Wait for a condition with timeout.
/// Prefer QTRY_VERIFY_WITH_TIMEOUT for new code — it is the idiomatic Qt 6 equivalent.
/// @param condition Boolean expression to wait for
/// @param timeoutMs Timeout in milliseconds
#define QVERIFY_TRUE_WAIT(condition, timeoutMs) QTRY_VERIFY_WITH_TIMEOUT(condition, timeoutMs)

/// Compare with polling timeout. Retries until actual == expected or timeout.
/// Wrapper around QTRY_COMPARE_WITH_TIMEOUT for consistency with QVERIFY_TRUE_WAIT.
#define QCOMPARE_TRUE_WAIT(actual, expected, timeoutMs) QTRY_COMPARE_WITH_TIMEOUT(actual, expected, timeoutMs)

/// Declare a parameterized test function pair
/// Creates both the test slot and its _data() companion
/// Usage: UT_PARAMETERIZED_TEST(myTest) in class declaration
#define UT_PARAMETERIZED_TEST(testName) \
    void testName();                    \
    void testName##_data()

// ============================================================================
// Test Debug Output
// ============================================================================

/// Print additional debug info (only shown on failure or in verbose mode)
#define TEST_DEBUG(msg) TestDebug::log(msg)

/// Utility class for conditional debug output
class TestDebug
{
public:
    static constexpr int kMaxBufferedMessages = 50;

    static void log(const QString& message);
    static void setVerbose(bool verbose);
    static bool isVerbose();
    static QStringList recentMessages();
    static void clearMessages();

private:
    static QStringList& messages();
    static bool& verbose();
};

// ============================================================================
// UnitTestBase
// ============================================================================

/// A log message that reached the message handler while a test function ran
struct TestLogMessage
{
    QtMsgType type = QtDebugMsg;
    QString category = {};
    QString message = {};
    QString stack = {};  ///< Where a critical message came from, if known
};

/// Base of both test harnesses. Each test function runs with strict log checking: cleanup() fails it on a log
/// message that was neither expected nor ignored. A derived harness supplies the captured messages.
class UnitTestBase : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(UnitTestBase)

public:
    explicit UnitTestBase(QObject* parent = nullptr);
    ~UnitTestBase() override;

    /// @name Waits which log what they waited for, where and how long, when they fail
    /// @{
    static bool waitForSignal(QSignalSpy& spy, std::chrono::milliseconds timeout, QStringView signalName = {}, std::source_location location = std::source_location::current());

    /// Whether the spy holds exactly expectedCount emissions now and until the timeout
    static bool signalCountStays(QSignalSpy& spy, int expectedCount, std::chrono::milliseconds timeout, QStringView signalName = {},
                                 std::source_location location = std::source_location::current());

    /// Wait until a signal spy reaches at least expectedCount emissions.
    static bool waitForSignalCount(QSignalSpy& spy, int expectedCount, std::chrono::milliseconds timeout, QStringView signalName = {},
                                   std::source_location location = std::source_location::current());

    static bool waitForCondition(const std::function<bool()>& condition, std::chrono::milliseconds timeout, QStringView conditionName = {},
                                 std::source_location location = std::source_location::current());

    /// Waits for a QObject to be deleted (QPointer becomes null) while draining deferred deletes.
    static bool waitForDeleted(const QPointer<QObject>& objectPtr, std::chrono::milliseconds timeout, QStringView objectName = {},
                               std::source_location location = std::source_location::current());

    /// @}

    /// @name int millisecond overloads
    /// @{
    static bool waitForSignal(QSignalSpy& spy, int timeoutMs, QStringView signalName = {}, std::source_location location = std::source_location::current())
    {
        return waitForSignal(spy, std::chrono::milliseconds(timeoutMs), signalName, location);
    }

    static bool signalCountStays(QSignalSpy& spy, int expectedCount, int timeoutMs, QStringView signalName = {}, std::source_location location = std::source_location::current())
    {
        return signalCountStays(spy, expectedCount, std::chrono::milliseconds(timeoutMs), signalName, location);
    }

    static bool waitForSignalCount(QSignalSpy& spy, int expectedCount, int timeoutMs, QStringView signalName = {}, std::source_location location = std::source_location::current())
    {
        return waitForSignalCount(spy, expectedCount, std::chrono::milliseconds(timeoutMs), signalName, location);
    }

    static bool waitForCondition(const std::function<bool()>& condition, int timeoutMs, QStringView conditionName = {},
                                 std::source_location location = std::source_location::current())
    {
        return waitForCondition(condition, std::chrono::milliseconds(timeoutMs), conditionName, location);
    }

    static bool waitForDeleted(const QPointer<QObject>& objectPtr, int timeoutMs, QStringView objectName = {}, std::source_location location = std::source_location::current())
    {
        return waitForDeleted(objectPtr, std::chrono::milliseconds(timeoutMs), objectName, location);
    }

    /// @}

    /// Process queued events/deferred deletes to stabilize teardown between tests.
    /// If iterations <= 0, CI-aware defaults are used.
    /// If waitMs < 0, CI-aware defaults are used. If waitMs == 0, no sleep between iterations.
    static void settleEventLoopForCleanup(int iterations = 0, int waitMs = 0);

    /// How long a test function or data row took, from init() to the end of cleanup()
    struct FunctionTime
    {
        QString name;
        std::chrono::milliseconds time;
    };

    const QList<FunctionTime>& functionTimes() const { return _functionTimes; }

    /// For the harness's message handler: keeps a warning or critical that is logged outside the test functions, whose
    /// cleanup() checks only what they log themselves. Called on any thread
    static void recordSuiteMessage(QtMsgType type, const QMessageLogContext& context, const QString& message);

protected slots:
    /// Called before each test function: clears the expectations and starts capturing the log
    virtual void init();

    /// Called after each test function: fails it on an unexpected log message or an expectation it did not verify
    virtual void cleanup();

protected:
    /// Folder of the running test function or data row. It is made on first use and deleted after cleanup().
    QString tempDirPath();

    /// Path of @a name in tempDirPath(). Nothing is created.
    QString tempFilePath(const QString& name);

    /// Write @a name in tempDirPath(), in place of a file that is there. Its folders are created.
    /// @return Path of the file, empty after failing the test
    QString writeTempFile(const QString& name, const QByteArray& data);

    /// Emits a one-time failure context dump for the currently running test function.
    void dumpFailureContextIfTestFailed(QStringView reason = {});

    /// Allows derived fixtures to append state to failure dumps.
    virtual QString failureContextSummary() const;

    /// Declare one required log message for the current test flow.
    /// Call this before the code that emits the message, then call
    /// verifyExpectedLogMessage() immediately after that code.
    ///
    /// @a category must be the exact Qt logging category string (e.g.
    /// "Utilities.QGCFileHelper"). An empty string is a precondition
    /// violation and will Q_ASSERT in debug builds.
    ///
    /// Contract:
    /// - Multiple pending expectations are allowed (FIFO verification order).
    /// - If verifyExpectedLogMessage() is never called, cleanup() fails.
    /// - After verifyExpectedLogMessage(), that expectation is consumed.
    void expectLogMessage(const char* category, QtMsgType type, const QRegularExpression& pattern);

    /// Verify and consume the next pending expectLogMessage() expectation.
    /// Fails the test if no matching message was captured after expectLogMessage().
    void verifyExpectedLogMessage();

    /// Permanently suppress all log messages matching @a pattern at level @a type
    /// in the given @a category for the duration of the test.
    ///
    /// @a category must be the exact Qt logging category string (e.g.
    /// "Utilities.QGCFileHelper"). An empty string is a precondition
    /// violation and will Q_ASSERT in debug builds.
    ///
    /// Use this sparingly and only as a last resort for non-deterministic or
    /// environment-dependent noise that cannot be tied to a precise call site.
    ///
    /// Prefer expectLogMessage(...) + verifyExpectedLogMessage() at specific
    /// points in the test whenever the log is part of the behavior under test.
    /// That pairing provides a stronger assertion and avoids masking regressions.
    void ignoreLogMessage(const char* category, QtMsgType type, const QRegularExpression& pattern);

    /// Forget what recordSuiteMessage() kept of an earlier suite
    static void clearSuiteMessages();

    /// Fails cleanupTestCase() on the messages that recordSuiteMessage() kept, but for those that a test function of the
    /// suite ignored
    void failOnSuiteMessages();

    /// Clear the captured messages and start capturing
    virtual void startLogCapture() = 0;

    /// Stop capturing
    virtual void stopLogCapture() = 0;

    /// Messages captured since startLogCapture(), oldest first
    virtual QList<TestLogMessage> capturedLogMessages() const = 0;

private:
    // Defined in UnitTestBase.cc to keep QRegularExpression out of test TUs.
    struct ExpectedLogMessages;
    std::unique_ptr<ExpectedLogMessages> _expectedLogMessages;
    std::unique_ptr<QTemporaryDir> _tempDir;

    QElapsedTimer _testTimer;
    QList<FunctionTime> _functionTimes;
    bool _failureContextDumped = false;
};
