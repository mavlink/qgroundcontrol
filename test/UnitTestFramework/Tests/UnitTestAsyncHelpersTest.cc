#include "UnitTestAsyncHelpersTest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

namespace {

class AsyncSignalEmitter final : public QObject
{
    Q_OBJECT

signals:
    void ping(int value);
    void toggled(bool state);
};

}  // namespace

void UnitTestAsyncHelpersTest::_testWaitForSignalSuccess()
{
    AsyncSignalEmitter emitter;
    QSignalSpy spy(&emitter, &AsyncSignalEmitter::ping);

    QTimer::singleShot(20, &emitter, [&emitter]() { emit emitter.ping(7); });
    QVERIFY(UnitTest::waitForSignal(spy, TestTimeout::shortMs(), QStringLiteral("ping")));

    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.first().first().toInt(), 7);
}

void UnitTestAsyncHelpersTest::_testWaitForSignalTimeout()
{
    AsyncSignalEmitter emitter;
    QSignalSpy spy(&emitter, &AsyncSignalEmitter::ping);

    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("Timeout waiting for signal")));
    QVERIFY(!UnitTest::waitForSignal(spy, 50, QStringLiteral("ping")));
    verifyExpectedLogMessage();
    QCOMPARE(spy.count(), 0);
}

void UnitTestAsyncHelpersTest::_testWaitForSignalCountSuccess()
{
    AsyncSignalEmitter emitter;
    QSignalSpy spy(&emitter, &AsyncSignalEmitter::toggled);

    QTimer::singleShot(10, &emitter, [&emitter]() { emit emitter.toggled(true); });
    QTimer::singleShot(20, &emitter, [&emitter]() { emit emitter.toggled(false); });
    QTimer::singleShot(30, &emitter, [&emitter]() { emit emitter.toggled(true); });

    QVERIFY(UnitTest::waitForSignalCount(spy, 3, TestTimeout::shortMs(), QStringLiteral("toggled")));
    QCOMPARE(spy.count(), 3);
}

void UnitTestAsyncHelpersTest::_testWaitForSignalCountAlreadySatisfied()
{
    AsyncSignalEmitter emitter;
    QSignalSpy spy(&emitter, &AsyncSignalEmitter::ping);

    emit emitter.ping(1);
    QVERIFY(UnitTest::waitForSignalCount(spy, 1, 1, QStringLiteral("ping")));
}

void UnitTestAsyncHelpersTest::_testSignalCountStays()
{
    AsyncSignalEmitter emitter;
    QSignalSpy spy(&emitter, &AsyncSignalEmitter::ping);

    QVERIFY_NO_SIGNAL_WAIT(spy, 20);
    emit emitter.ping(1);
    QVERIFY_SIGNAL_COUNT_STAYS(spy, 1, 20);
}

void UnitTestAsyncHelpersTest::_testSignalCountStaysFails_data()
{
    QTest::addColumn<int>("before");
    QTest::addColumn<int>("queued");
    QTest::addColumn<int>("expected");

    QTest::newRow("emitted before the wait") << 1 << 0 << 0;
    QTest::newRow("emitted during the wait") << 0 << 1 << 0;
    QTest::newRow("one more during the wait") << 1 << 1 << 1;
    QTest::newRow("fewer than expected") << 1 << 0 << 2;
}

void UnitTestAsyncHelpersTest::_testSignalCountStaysFails()
{
    QFETCH(int, before);
    QFETCH(int, queued);
    QFETCH(int, expected);

    AsyncSignalEmitter emitter;
    QSignalSpy spy(&emitter, &AsyncSignalEmitter::ping);
    for (int i = 0; i < before; ++i) {
        emit emitter.ping(i);
    }
    for (int i = 0; i < queued; ++i) {
        QMetaObject::invokeMethod(&emitter, [&emitter] { emit emitter.ping(0); }, Qt::QueuedConnection);
    }

    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("Unexpected signal count")));
    QVERIFY(!UnitTest::signalCountStays(spy, expected, TestTimeout::shortMs(), QStringLiteral("ping")));
    verifyExpectedLogMessage();
}

void UnitTestAsyncHelpersTest::_testWaitForConditionSuccess()
{
    bool ready = false;
    QTimer::singleShot(15, this, [&ready]() { ready = true; });

    QVERIFY(UnitTest::waitForCondition([&ready]() { return ready; }, TestTimeout::shortMs(), QStringLiteral("ready")));
}

void UnitTestAsyncHelpersTest::_testWaitForConditionTimeout()
{
    bool ready = false;
    // The message names the line which waited, for the many conditions without a name of their own
    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("Timeout waiting for condition ready at UnitTestAsyncHelpersTest\\.cc:\\d+ ")));
    QVERIFY(!UnitTest::waitForCondition([&ready]() { return ready; }, 50, QStringLiteral("ready")));
    verifyExpectedLogMessage();
}

void UnitTestAsyncHelpersTest::_testWaitMacros()
{
    AsyncSignalEmitter emitter;

    QSignalSpy signalSpy(&emitter, &AsyncSignalEmitter::ping);
    QTimer::singleShot(10, &emitter, [&emitter]() { emit emitter.ping(42); });
    QVERIFY_SIGNAL_WAIT(signalSpy, TestTimeout::shortMs());

    QSignalSpy countSpy(&emitter, &AsyncSignalEmitter::toggled);
    QTimer::singleShot(10, &emitter, [&emitter]() { emit emitter.toggled(true); });
    QTimer::singleShot(20, &emitter, [&emitter]() { emit emitter.toggled(false); });
    QVERIFY_SIGNAL_COUNT_WAIT(countSpy, 2, TestTimeout::shortMs());
}

#include "UnitTestAsyncHelpersTest.moc"

UT_REGISTER_TEST_LIGHTWEIGHT(UnitTestAsyncHelpersTest)
