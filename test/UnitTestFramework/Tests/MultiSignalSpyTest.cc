#include "MultiSignalSpyTest.h"

#include <memory>

#include <QtCore/QObject>
#include <QtCore/QRegularExpression>
#include <QtTest/QTest>

#include "MultiSignalSpy.h"

// Test object with signals for MultiSignalSpy testing
class TestEmitter : public QObject
{
    Q_OBJECT
public:
    explicit TestEmitter(QObject* parent = nullptr)
        : QObject(parent)
    {}

    void emitSignal1() { emit signal1(); }

    void emitSignal2() { emit signal2(); }

    void emitSignal3() { emit signal3(); }

    void emitValueChanged(int value) { emit valueChanged(value); }

    void emitBoolChanged(bool value) { emit boolChanged(value); }

    void emitStringChanged(const QString& value) { emit stringChanged(value); }

signals:
    void signal1();
    void signal2();
    void signal3();
    void valueChanged(int value);
    void boolChanged(bool value);
    void stringChanged(const QString& value);
};

// ============================================================================
// Initialization Tests
// ============================================================================
void MultiSignalSpyTest::_testInitWithNullEmitter()
{
    MultiSignalSpy spy;
    expectLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("Null signalEmitter")));
    QVERIFY(!spy.init(nullptr));
    verifyExpectedLogMessage();
    QVERIFY(!spy.isValid());
}

void MultiSignalSpyTest::_testInitWithValidEmitter()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    QVERIFY(spy.init(&emitter));
    QVERIFY(spy.isValid());
    QVERIFY(spy.signalCount() > 0);
}

void MultiSignalSpyTest::_testInitWithSpecificSignals()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    QVERIFY(spy.init(&emitter, {"signal1", "signal2"}));
    QVERIFY(spy.isValid());
    QCOMPARE(spy.signalCount(), 2);
    QVERIFY(spy.hasSignal("signal1"));
    QVERIFY(spy.hasSignal("signal2"));
    QVERIFY(!spy.hasSignal("signal3"));
}

void MultiSignalSpyTest::_testInitWithEmptySignalList()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    expectLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("Empty signal list")));
    QVERIFY(!spy.init(&emitter, {}));
    verifyExpectedLogMessage();
    QVERIFY(!spy.isValid());
}

void MultiSignalSpyTest::_testInitWithInvalidSignalName()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    expectLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("Signal not found:")));
    QVERIFY(!spy.init(&emitter, {"nonExistentSignal"}));
    verifyExpectedLogMessage();
    QVERIFY(!spy.isValid());
}

void MultiSignalSpyTest::_testReInitCleansUp()
{
    auto emitter1 = std::make_unique<TestEmitter>();
    TestEmitter emitter2;
    MultiSignalSpy spy;
    // First init
    QVERIFY(spy.init(emitter1.get(), {"signal1"}));
    emitter1->emitSignal1();
    QCOMPARE(spy.count("signal1"), 1);
    // Re-init should clean up previous state
    QVERIFY(spy.init(&emitter2, {"signal2"}));
    QVERIFY(!spy.hasSignal("signal1"));
    QVERIFY(spy.hasSignal("signal2"));
    QCOMPARE(spy.count("signal2"), 0);
    // The previous emitter no longer matters
    emitter1.reset();
    QVERIFY(spy.isValid());
    emitter2.emitSignal2();
    QVERIFY(spy.emittedOnce("signal2"));
}

void MultiSignalSpyTest::_testEmissionsOutliveEmitter()
{
    auto emitter = std::make_unique<TestEmitter>();
    MultiSignalSpy spy;
    QVERIFY(spy.init(emitter.get(), {"valueChanged", "signal1"}));
    emitter->emitValueChanged(42);
    emitter.reset();

    QVERIFY(!spy.isValid());
    QVERIFY(!spy.noneEmitted());
    QVERIFY(!spy.notEmitted("valueChanged"));
    QVERIFY(spy.notEmitted("signal1"));
    QVERIFY(spy.onlyEmittedOnce("valueChanged"));
    QCOMPARE(spy.argument<int>("valueChanged"), 42);
    QVERIFY(!spy.waitForSignal("signal1"));
}

// ============================================================================
// Constants Tests
// ============================================================================
void MultiSignalSpyTest::_testMaxSignalsConstant()
{
    // kMaxSignals should be 64 (quint64 bitmask limitation)
    QCOMPARE(MultiSignalSpy::kMaxSignals, 64);
}

// ============================================================================
// isValid Tests
// ============================================================================
void MultiSignalSpyTest::_testIsValidAfterInit()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    QVERIFY(spy.init(&emitter));
    QVERIFY(spy.isValid());
}

void MultiSignalSpyTest::_testIsValidBeforeInit()
{
    MultiSignalSpy spy;
    QVERIFY(!spy.isValid());
    QVERIFY(!spy.noneEmitted());
}

// ============================================================================
// Signal Checking Tests
// ============================================================================
void MultiSignalSpyTest::_testCheckSignalNotEmitted()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    // Signal not emitted, emittedOnce should return false
    QVERIFY(!spy.emittedOnce("signal1"));
}

void MultiSignalSpyTest::_testCheckSignalEmittedOnce()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    emitter.emitSignal1();
    QVERIFY(spy.emittedOnce("signal1"));
}

void MultiSignalSpyTest::_testCheckSignalEmittedMultiple()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    emitter.emitSignal1();
    emitter.emitSignal1();
    // emittedOnce expects exactly 1, emitted expects at least 1
    QVERIFY(!spy.emittedOnce("signal1"));
    QVERIFY(spy.emitted("signal1"));
}

void MultiSignalSpyTest::_testCheckOnlySignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2"});
    emitter.emitSignal1();
    QVERIFY(spy.onlyEmittedOnce("signal1"));
    // Emit signal2, now onlyEmittedOnce should fail
    emitter.emitSignal2();
    spy.clearAllSignals();
    emitter.emitSignal1();
    emitter.emitSignal2();
    QVERIFY(!spy.onlyEmittedOnce("signal1"));
}

void MultiSignalSpyTest::_testCheckNoSignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    QVERIFY(spy.notEmitted("signal1"));
    emitter.emitSignal1();
    QVERIFY(!spy.notEmitted("signal1"));

    ignoreLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("Signal not monitored")));
    QVERIFY(!spy.notEmitted("unmonitoredSignal"));
}

void MultiSignalSpyTest::_testCheckNoSignals()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2"});
    QVERIFY(spy.noneEmitted());
    emitter.emitSignal1();
    QVERIFY(!spy.noneEmitted());
}

// ============================================================================
// Clear Tests
// ============================================================================
void MultiSignalSpyTest::_testClearSignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2"});
    emitter.emitSignal1();
    emitter.emitSignal2();
    spy.clearSignal("signal1");
    QCOMPARE(spy.count("signal1"), 0);
    QCOMPARE(spy.count("signal2"), 1);
}

void MultiSignalSpyTest::_testClearAllSignals()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2"});
    emitter.emitSignal1();
    emitter.emitSignal2();
    spy.clearAllSignals();
    QCOMPARE(spy.count("signal1"), 0);
    QCOMPARE(spy.count("signal2"), 0);
}

void MultiSignalSpyTest::_testClearMultipleSignals()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2", "signal3"});
    emitter.emitSignal1();
    emitter.emitSignal2();
    emitter.emitSignal3();
    spy.clearSignal("signal1");
    spy.clearSignal("signal2");
    QCOMPARE(spy.count("signal1"), 0);
    QCOMPARE(spy.count("signal2"), 0);
    QCOMPARE(spy.count("signal3"), 1);
}

// ============================================================================
// Wait Tests
// ============================================================================
void MultiSignalSpyTest::_testWaitForSignalAlreadyEmitted()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    // Emit first, then wait should return immediately
    emitter.emitSignal1();
    QVERIFY(spy.waitForSignal("signal1", 100));
}

// ============================================================================
// Access Tests
// ============================================================================
void MultiSignalSpyTest::_testSpyForKnownSignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    QSignalSpy* s = spy.spy("signal1");
    QVERIFY2(s != nullptr, "spy() returned null for known signal");
    QVERIFY(s->isValid());
}

void MultiSignalSpyTest::_testSpyForUnknownSignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    expectLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("Signal not monitored:")));
    QSignalSpy* s = spy.spy("nonExistent");
    verifyExpectedLogMessage();
    QVERIFY(s == nullptr);
}

void MultiSignalSpyTest::_testCountForSignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    QCOMPARE(spy.count("signal1"), 0);
    emitter.emitSignal1();
    QCOMPARE(spy.count("signal1"), 1);
    emitter.emitSignal1();
    emitter.emitSignal1();
    QCOMPARE(spy.count("signal1"), 3);
}

void MultiSignalSpyTest::_testSignalNames()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2"});
    QStringList names = spy.signalNames();
    QCOMPARE(names.size(), 2);
    QVERIFY(names.contains("signal1"));
    QVERIFY(names.contains("signal2"));
}

void MultiSignalSpyTest::_testSignalCount()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2", "signal3"});
    QCOMPARE(spy.signalCount(), 3);
}

void MultiSignalSpyTest::_testHasSignal()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    QVERIFY(spy.hasSignal("signal1"));
    QVERIFY(!spy.hasSignal("signal2"));
}

// ============================================================================
// Summary Tests
// ============================================================================
void MultiSignalSpyTest::_testSummaryNoSignals()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    QString summary = spy.summary();
    QCOMPARE(summary, QStringLiteral("(no signals)"));
}

void MultiSignalSpyTest::_testSummaryWithSignals()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1"});
    emitter.emitSignal1();
    emitter.emitSignal1();
    QString summary = spy.summary();
    QVERIFY(summary.contains("signal1=2"));
}

void MultiSignalSpyTest::_testTotalEmissions()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2"});
    QCOMPARE(spy.totalEmissions(), 0);
    emitter.emitSignal1();
    emitter.emitSignal2();
    emitter.emitSignal1();
    QCOMPARE(spy.totalEmissions(), 3);
}

void MultiSignalSpyTest::_testUniqueSignalsEmitted()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    spy.init(&emitter, {"signal1", "signal2", "signal3"});
    QCOMPARE(spy.uniqueSignalsEmitted(), 0);
    emitter.emitSignal1();
    emitter.emitSignal1();
    QCOMPARE(spy.uniqueSignalsEmitted(), 1);
    emitter.emitSignal2();
    QCOMPARE(spy.uniqueSignalsEmitted(), 2);
}

// ============================================================================
// Argument Extraction Tests
// ============================================================================
void MultiSignalSpyTest::_testArgumentExtraction()
{
    TestEmitter emitter;
    MultiSignalSpy spy;
    QVERIFY(spy.init(&emitter, {"valueChanged", "boolChanged", "stringChanged"}));
    emitter.emitValueChanged(42);
    emitter.emitBoolChanged(true);
    emitter.emitStringChanged(QStringLiteral("123"));
    QCOMPARE(spy.argument<int>("valueChanged"), 42);
    QVERIFY(spy.argument<bool>("boolChanged"));
    QCOMPARE(spy.argument<int>("stringChanged"), 123);

    emitter.emitStringChanged(QStringLiteral("abc"));
    expectLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("^No int argument 0 in emission 1 of stringChanged")));
    QCOMPARE(spy.argument<int>("stringChanged", 1), 0);
    verifyExpectedLogMessage();
}

void MultiSignalSpyTest::_testMissingArgument_data()
{
    QTest::addColumn<int>("emission");
    QTest::addColumn<int>("argIndex");

    QTest::newRow("emission") << 1 << 0;
    QTest::newRow("argument") << 0 << 1;
}

void MultiSignalSpyTest::_testMissingArgument()
{
    QFETCH(const int, emission);
    QFETCH(const int, argIndex);

    TestEmitter emitter;
    MultiSignalSpy spy;
    QVERIFY(spy.init(&emitter, {"valueChanged"}));
    emitter.emitValueChanged(42);
    expectLogMessage("Test.MultiSignalSpy", QtWarningMsg, QRegularExpression(QStringLiteral("^No int argument %1 in emission %2 of valueChanged").arg(argIndex).arg(emission)));
    QCOMPARE(spy.argument<int>("valueChanged", emission, argIndex), 0);
    verifyExpectedLogMessage();
}

#include "MultiSignalSpyTest.moc"

UT_REGISTER_TEST(MultiSignalSpyTest)
