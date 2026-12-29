#include "UnitTestBase.h"

#include <atomic>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSet>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(UnitTestLog, "Test.UnitTest")

static std::atomic<bool> s_inTestFunction{false};
static QBasicMutex s_suiteMessagesMutex;
Q_GLOBAL_STATIC(QList<TestLogMessage>, s_suiteMessages)

struct UnitTestBase::ExpectedLogMessages
{
    struct Entry
    {
        QtMsgType type;
        QRegularExpression pattern;
        QString category;

        bool matches(const TestLogMessage& message) const { return (message.type == type) && (message.category == category) && pattern.match(message.message).hasMatch(); }
        bool operator==(const Entry&) const = default;
    };

    struct PendingExpectation
    {
        Entry entry;
        qsizetype startIndex = 0;
    };

    /// The line that a failure shows for @a message, or an empty string if @a ignored covers it
    static QString describeUnlessIgnored(const TestLogMessage& message, const QList<Entry>& ignored);

    QList<Entry> ignored;
    /// What any test function so far has ignored. Such a message can also arrive after that function's cleanup()
    QList<Entry> ignoredInSuite;
    QList<PendingExpectation> pending;
    QSet<qsizetype> consumedMessageIndices;
};

// ============================================================================
// TestDebug Implementation
// ============================================================================

QStringList& TestDebug::messages()
{
    static QStringList s_messages;
    return s_messages;
}

bool& TestDebug::verbose()
{
    static bool s_verbose = qEnvironmentVariableIsSet("QGC_TEST_VERBOSE");
    return s_verbose;
}

void TestDebug::log(const QString& message)
{
    messages().append(message);
    while (messages().size() > kMaxBufferedMessages) {
        messages().removeFirst();
    }

    if (isVerbose()) {
        qCDebug(UnitTestLog) << message;
    }
}

void TestDebug::setVerbose(bool v)
{
    verbose() = v;
}

bool TestDebug::isVerbose()
{
    return verbose();
}

QStringList TestDebug::recentMessages()
{
    return messages();
}

void TestDebug::clearMessages()
{
    messages().clear();
}

namespace {

constexpr int kMaxTimeoutDebugMessages = 10;

QString currentTestName()
{
    const char* functionName = QTest::currentTestFunction();
    const char* dataTag = QTest::currentDataTag();

    QString testName = functionName ? QString::fromLatin1(functionName) : QStringLiteral("<unknown>");
    if (dataTag && dataTag[0] != '\0') {
        testName += QStringLiteral(" [") + QString::fromLatin1(dataTag) + QStringLiteral("]");
    }

    return testName;
}

void logRecentDebugMessages(const char* header)
{
    const QStringList debugMessages = TestDebug::recentMessages();
    if (debugMessages.isEmpty()) {
        return;
    }

    qCWarning(UnitTestLog) << header;

    const int startIndex = qMax(0, debugMessages.size() - kMaxTimeoutDebugMessages);
    for (int i = startIndex; i < debugMessages.size(); ++i) {
        qCWarning(UnitTestLog) << "  " << debugMessages.at(i);
    }
}

/// Logs why a waitFor*() helper failed. @a details follow the timeout, such as ", count:3".
void logWaitFailure(const char* failure, QStringView name, const std::source_location& location, const QElapsedTimer& waitTimer, std::chrono::milliseconds timeout,
                    const QString& details = {})
{
    const QString callSite = QStringLiteral("%1:%2").arg(QFileInfo(QString::fromUtf8(location.file_name())).fileName()).arg(location.line());
    qCWarning(UnitTestLog).noquote() << failure << (name.isEmpty() ? QStringLiteral("<unnamed>") : name.toString()) << "at" << callSite << "in" << currentTestName() << "after"
                                     << waitTimer.elapsed() << "ms (timeout:" << timeout.count() << "ms" + details + ")";
    logRecentDebugMessages("Recent test debug messages:");
}

}  // anonymous namespace

// ============================================================================
// UnitTestBase Implementation
// ============================================================================

UnitTestBase::UnitTestBase(QObject* parent)
    : QObject(parent)
    , _expectedLogMessages(std::make_unique<ExpectedLogMessages>())
{}

UnitTestBase::~UnitTestBase() = default;

bool UnitTestBase::waitForSignal(QSignalSpy& spy, std::chrono::milliseconds timeout, QStringView signalName, std::source_location location)
{
    QElapsedTimer waitTimer;
    waitTimer.start();

    if (spy.wait(timeout)) {
        return true;
    }

    logWaitFailure("Timeout waiting for signal", signalName, location, waitTimer, timeout, QStringLiteral(", count:%1").arg(spy.count()));
    return false;
}

bool UnitTestBase::waitForNoSignal(QSignalSpy& spy, std::chrono::milliseconds timeout, QStringView signalName, std::source_location location)
{
    const int initialCount = spy.count();
    QElapsedTimer waitTimer;
    waitTimer.start();

    const bool signalReceived = QTest::qWaitFor([&spy, initialCount]() { return spy.count() > initialCount; }, timeout);
    if (!signalReceived) {
        return true;
    }

    logWaitFailure("Unexpected signal", signalName, location, waitTimer, timeout, QStringLiteral(", initial:%1, current:%2").arg(initialCount).arg(spy.count()));
    return false;
}

bool UnitTestBase::waitForSignalCount(QSignalSpy& spy, int expectedCount, std::chrono::milliseconds timeout, QStringView signalName, std::source_location location)
{
    if (expectedCount <= 0 || spy.count() >= expectedCount) {
        return true;
    }

    QElapsedTimer waitTimer;
    waitTimer.start();

    // QSignalSpy::wait spins an event loop; QTest::qWaitFor sleeps 10 ms between event passes,
    // which throttles multi-message exchanges such as MockLink FTP transfers.
    while (spy.count() < expectedCount) {
        const std::chrono::milliseconds remaining = timeout - std::chrono::milliseconds(waitTimer.elapsed());
        if ((remaining <= std::chrono::milliseconds::zero()) || !spy.wait(remaining)) {
            break;
        }
    }
    if (spy.count() >= expectedCount) {
        return true;
    }

    logWaitFailure("Timeout waiting for signal count", signalName, location, waitTimer, timeout, QStringLiteral(", expected:%1, actual:%2").arg(expectedCount).arg(spy.count()));
    return false;
}

bool UnitTestBase::waitForCondition(const std::function<bool()>& condition, std::chrono::milliseconds timeout, QStringView conditionName, std::source_location location)
{
    QElapsedTimer waitTimer;
    waitTimer.start();

    // QTest::qWaitFor sleeps 10 ms between event passes, which slows exchanges of many messages such as a vehicle's
    // initial connect. The timer wakes the event loop to check conditions that no event announces.
    QTimer wakeUp;
    wakeUp.start(std::chrono::milliseconds(10));
    bool met = condition();
    while (!met && (waitTimer.durationElapsed() < timeout)) {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        met = condition();
    }
    if (met) {
        return true;
    }

    logWaitFailure("Timeout waiting for condition", conditionName, location, waitTimer, timeout);
    return false;
}

bool UnitTestBase::waitForDeleted(const QPointer<QObject>& objectPtr, std::chrono::milliseconds timeout, QStringView objectName, std::source_location location)
{
    if (objectPtr.isNull()) {
        return true;
    }

    if (timeout <= std::chrono::milliseconds::zero()) {
        timeout = std::chrono::milliseconds(TestTimeout::mediumMs());
    }

    QElapsedTimer waitTimer;
    waitTimer.start();

    const bool deleted = QTest::qWaitFor(
        [&objectPtr]() {
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return objectPtr.isNull();
        },
        timeout);
    if (deleted) {
        return true;
    }

    logWaitFailure("Timeout waiting for QObject deletion", objectName, location, waitTimer, timeout);
    return false;
}

void UnitTestBase::settleEventLoopForCleanup(int iterations, int waitMs)
{
    if (iterations <= 0) {
        iterations = TestTimeout::isCI() ? 6 : 3;
    }
    if (waitMs < 0) {
        waitMs = TestTimeout::isCI() ? 10 : 5;
    }

    for (int i = 0; i < iterations; ++i) {
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (i < iterations - 1 && waitMs > 0) {
            QTest::qWait(waitMs);
        }
    }
}

void UnitTestBase::expectLogMessage(const char* category, QtMsgType type, const QRegularExpression& pattern)
{
    Q_ASSERT_X(category && *category != '\0', "expectLogMessage",
               "category must not be empty — use the exact Qt logging category string (e.g. "
               "\"Utilities.QGCFileHelper\")");
    _expectedLogMessages->pending.append({
        .entry = {type, pattern, QString::fromLatin1(category)},
        .startIndex = capturedLogMessages().size(),
    });
}

void UnitTestBase::verifyExpectedLogMessage()
{
    if (_expectedLogMessages->pending.isEmpty()) {
        QFAIL("verifyExpectedLogMessage called with no pending expectLogMessage.");
    }

    const ExpectedLogMessages::PendingExpectation expected = _expectedLogMessages->pending.takeFirst();

    const QList<TestLogMessage> allMsgs = capturedLogMessages();
    for (qsizetype i = expected.startIndex; i < allMsgs.size(); ++i) {
        if (!_expectedLogMessages->consumedMessageIndices.contains(i) && expected.entry.matches(allMsgs[i])) {
            _expectedLogMessages->consumedMessageIndices.insert(i);
            return;
        }
    }

    const QString detail =
        QStringLiteral("Expected log message was not captured after expectLogMessage. pattern='%1' category='%2'").arg(expected.entry.pattern.pattern(), expected.entry.category);
    QFAIL(qPrintable(detail));
}

void UnitTestBase::ignoreLogMessage(const char* category, QtMsgType type, const QRegularExpression& pattern)
{
    Q_ASSERT_X(category && *category != '\0', "ignoreLogMessage",
               "category must not be empty — use the exact Qt logging category string (e.g. "
               "\"Utilities.QGCFileHelper\")");
    const ExpectedLogMessages::Entry entry{type, pattern, QString::fromLatin1(category)};
    _expectedLogMessages->ignored.append(entry);
    if (!_expectedLogMessages->ignoredInSuite.contains(entry)) {
        _expectedLogMessages->ignoredInSuite.append(entry);
    }
}

void UnitTestBase::init()
{
    _failureContextDumped = false;
    _testTimer.start();
    _expectedLogMessages->ignored.clear();
    _expectedLogMessages->pending.clear();
    _expectedLogMessages->consumedMessageIndices.clear();

    startLogCapture();
    s_inTestFunction.store(true, std::memory_order_relaxed);
}

void UnitTestBase::cleanup()
{
    const auto timeGuard = qScopeGuard([this] { _functionTimes.append({currentTestName(), std::chrono::milliseconds(_testTimer.elapsed())}); });
    dumpFailureContextIfTestFailed(QStringLiteral("cleanup"));
    // Again on the way out, for a failure the checks below raise: QFAIL returns from here.
    const auto dumpGuard = qScopeGuard([this] { dumpFailureContextIfTestFailed(QStringLiteral("cleanup")); });

    // Keep log capture enabled through the settle/verification phase so warnings
    // emitted while draining queued events are still subject to strict checking.
    // The scope guard guarantees capture is disabled on every exit path, including
    // the early returns taken by the QFAIL macros below.
    const auto captureGuard = qScopeGuard([this] {
        s_inTestFunction.store(false, std::memory_order_relaxed);
        stopLogCapture();
    });
    const auto tempDirGuard = qScopeGuard([this] { _tempDir.reset(); });

    // Drain queued events and flush DeferredDelete across several passes to
    // prevent cross-test contamination; a single qWait(0) pass is insufficient.
    settleEventLoopForCleanup();

    // Fail the test if any unexpected captured log messages were emitted (strict mode).
    // Skip if the test already failed to avoid noisy double-failure reports.
    if (QTest::currentTestFailed()) {
        return;
    }

    if (!_expectedLogMessages->pending.isEmpty()) {
        const auto expected = _expectedLogMessages->pending.front().entry;
        _expectedLogMessages->pending.clear();
        const QString detail = QStringLiteral("expectLogMessage was called without a matching verifyExpectedLogMessage. pattern='%1' category='%2'")
                                   .arg(expected.pattern.pattern(), expected.category);
        QFAIL(qPrintable(detail));
    }

    const QList<TestLogMessage> allMsgs = capturedLogMessages();
    QString strictDetails;
    for (qsizetype i = 0; i < allMsgs.size(); ++i) {
        if (!_expectedLogMessages->consumedMessageIndices.contains(i)) {
            strictDetails += ExpectedLogMessages::describeUnlessIgnored(allMsgs[i], _expectedLogMessages->ignored);
        }
    }

    if (!strictDetails.isEmpty()) {
        QFAIL(qPrintable(QStringLiteral("Unexpected log messages (strict mode):\n%1").arg(strictDetails)));
    }
}

void UnitTestBase::recordSuiteMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    // The harness itself logs the context of a failure
    if (s_inTestFunction.load(std::memory_order_relaxed) || ((type != QtWarningMsg) && (type != QtCriticalMsg)) || (qstrcmp(context.category, UnitTestLog().categoryName()) == 0)) {
        return;
    }
    const QMutexLocker locker(&s_suiteMessagesMutex);
    s_suiteMessages->append({.type = type, .category = QString::fromLatin1(context.category), .message = message});
}

void UnitTestBase::clearSuiteMessages()
{
    const QMutexLocker locker(&s_suiteMessagesMutex);
    s_suiteMessages->clear();
}

void UnitTestBase::failOnSuiteMessages()
{
    QString unexpected;
    {
        const QMutexLocker locker(&s_suiteMessagesMutex);
        for (const TestLogMessage& message : std::as_const(*s_suiteMessages)) {
            unexpected += ExpectedLogMessages::describeUnlessIgnored(message, _expectedLogMessages->ignoredInSuite);
        }
    }
    if (!unexpected.isEmpty()) {
        QFAIL(qPrintable(QStringLiteral("Unexpected log messages outside the test functions:\n%1").arg(unexpected)));
    }
}

QString UnitTestBase::ExpectedLogMessages::describeUnlessIgnored(const TestLogMessage& message, const QList<Entry>& ignored)
{
    for (const Entry& entry : ignored) {
        if (entry.matches(message)) {
            return {};
        }
    }
    const char* lvl = (message.type == QtDebugMsg) ? "debug"
        : (message.type == QtWarningMsg)           ? "warning"
        : (message.type == QtInfoMsg)              ? "info"
        : (message.type == QtCriticalMsg)
        ? "critical"
        : "other";
    return QStringLiteral("  [%1][%2] %3\n").arg(QLatin1String(lvl), message.category, message.message) + message.stack;
}

QString UnitTestBase::tempDirPath()
{
    if (!_tempDir) {
        _tempDir = std::make_unique<QTemporaryDir>();
        if (!_tempDir->isValid()) {
            QTest::qFail(qPrintable(QStringLiteral("Cannot create a temporary folder: %1").arg(_tempDir->errorString())), __FILE__, __LINE__);
        }
    }
    return _tempDir->path();
}

QString UnitTestBase::tempFilePath(const QString& name)
{
    return QDir(tempDirPath()).filePath(name);
}

QString UnitTestBase::writeTempFile(const QString& name, const QByteArray& data)
{
    const QString path = tempFilePath(name);
    QFile file(path);
    if (!QDir().mkpath(QFileInfo(path).path()) || !file.open(QIODevice::WriteOnly) || (file.write(data) != data.size()) || !file.flush()) {
        QTest::qFail(qPrintable(QStringLiteral("Cannot write %1: %2").arg(path, file.errorString())), __FILE__, __LINE__);
        return {};
    }
    return path;
}

void UnitTestBase::dumpFailureContextIfTestFailed(QStringView reason)
{
    if (_failureContextDumped || !QTest::currentTestFailed()) {
        return;
    }

    _failureContextDumped = true;

    const QString testFunction = currentTestName();
    if (reason.isEmpty()) {
        qCWarning(UnitTestLog) << "Failure context dump for" << objectName() << "::" << testFunction;
    } else {
        qCWarning(UnitTestLog) << "Failure context dump for" << objectName() << "::" << testFunction << "(" << reason.toString() << ")";
    }

    qCWarning(UnitTestLog) << "Failed after running for" << _testTimer.elapsed() << "ms";

    const QString fixtureSummary = failureContextSummary();
    if (!fixtureSummary.isEmpty()) {
        qCWarning(UnitTestLog) << "Fixture state:";
        const QStringList lines = fixtureSummary.split('\n', Qt::SkipEmptyParts);
        for (const QString& line : lines) {
            qCWarning(UnitTestLog).noquote() << "  " << line;
        }
    }

    logRecentDebugMessages("Recent test debug messages:");
}

QString UnitTestBase::failureContextSummary() const
{
    return {};
}
