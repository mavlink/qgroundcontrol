#include "UnitTestRunner.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <utility>

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QIODevice>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMetaClassInfo>
#include <QtCore/QMetaMethod>
#include <QtTest/QTest>

#include "UnitTest.h"
#include "UnitTestLabels.h"

namespace {

struct Registration
{
    QString name;
    bool standalone;
    const QMetaObject* metaObject;
    std::unique_ptr<UnitTest> (*create)();
};

/// Filled before main()
QList<Registration>& testList()
{
    static QList<Registration> tests;
    return tests;
}

const Registration* findTest(QStringView name)
{
    const QList<Registration>& tests = testList();
    const auto test = std::ranges::find(tests, name, &Registration::name);
    return (test == tests.cend()) ? nullptr : &*test;
}

bool matchesLabels(const Registration& test, const QStringList& labels)
{
    if (labels.isEmpty()) {
        return true;
    }
    const QStringList own = QGCUnitTest::testLabels().value(test.name);
    return std::ranges::any_of(labels, [&own](const QString& label) { return own.contains(label, Qt::CaseInsensitive); });
}

}  // namespace

bool UnitTest::_registerTest(const QString& name, bool standalone, const QMetaObject& metaObject, std::unique_ptr<UnitTest> (*create)())
{
    testList().append({name, standalone, &metaObject, create});
    return true;
}

namespace UnitTestRunner {

QStringList registeredTests(const QStringList& labelFilter)
{
    QStringList names;
    for (const Registration& test : testList()) {
        if (matchesLabels(test, labelFilter)) {
            names.append(test.name);
        }
    }
    return names;
}

QStringList standaloneTests()
{
    QStringList names;
    for (const Registration& test : testList()) {
        if (test.standalone) {
            names.append(test.name);
        }
    }
    return names;
}

bool isLightweightTest(QStringView testName)
{
    const Registration* const test = findTest(testName);
    return test && QGCUnitTest::lightweightTests().contains(test->name);
}

QStringList testFunctionNames(const QMetaObject& metaObject, TestShard shard)
{
    // Mirrors QTest's isValidSlot(): private, parameterless void slots other than _data and fixture slots
    QStringList names;
    for (int i = 0; i < metaObject.methodCount(); ++i) {
        const QMetaMethod method = metaObject.method(i);
        if ((method.access() != QMetaMethod::Private) || (method.parameterCount() != 0) || (method.returnType() != QMetaType::Void) || (method.methodType() != QMetaMethod::Slot)) {
            continue;
        }
        const QByteArray name = method.name();
        if (name.isEmpty() || name.endsWith("_data") || (name == "initTestCase") || (name == "cleanupTestCase") || (name == "init") || (name == "cleanup")) {
            continue;
        }
        names.append(QString::fromLatin1(name));
    }

    if (shard.count == 0) {
        return names;
    }
    if ((shard.index == 0) || (shard.index > shard.count) || (shard.index > names.size())) {
        return {};
    }

    // Assign longest first, breaking ties by declaration order and then shard index. Equal weights
    // reproduce round-robin selection. Every process must use the same estimates, even on a cold run.
    struct Function
    {
        qsizetype index;
        int durationMs;
    };
    QList<Function> functions;
    for (qsizetype i = 0; i < names.size(); ++i) {
        const QByteArray key = QByteArrayLiteral("durationMs.") + names.at(i).toLatin1();
        const int info = metaObject.indexOfClassInfo(key.constData());
        const int durationMs = (info < 0) ? 1 : QByteArray(metaObject.classInfo(info).value()).toInt();
        functions.append({i, std::max(1, durationMs)});
    }
    std::ranges::stable_sort(functions, std::ranges::greater{}, &Function::durationMs);

    QList<qint64> loads(std::min<qsizetype>(shard.count, names.size()), 0);
    QList<bool> selected(names.size());
    for (const Function& function : std::as_const(functions)) {
        const auto lightest = std::ranges::min_element(loads);
        *lightest += function.durationMs;
        selected[function.index] = ((lightest - loads.begin()) + 1 == shard.index);
    }

    QStringList shardNames;
    for (qsizetype i = 0; i < names.size(); ++i) {
        if (selected.at(i)) {
            shardNames.append(names.at(i));
        }
    }
    return shardNames;
}

QStringList testFunctionNames(QStringView testName)
{
    const Registration* const test = findTest(testName);
    return test ? testFunctionNames(*test->metaObject) : QStringList();
}

QString testOutputFileName(const QString& outputFile, const QString& testName, TestShard shard)
{
    QString suffix = QStringLiteral("-") + testName;
    if (shard.count > 0) {
        suffix += QStringLiteral(".%1").arg(shard.index);
    }

    QString fileName = outputFile;
    if (fileName.endsWith(QStringLiteral(".xml"))) {
        fileName.insert(fileName.length() - 4, suffix);
    } else {
        fileName += suffix + QStringLiteral(".xml");
    }
    return fileName;
}

QString slowestFunctions(QList<UnitTestBase::FunctionTime> times)
{
    constexpr qsizetype kMaxFunctions = 3;
    (void) times.removeIf([](const UnitTestBase::FunctionTime& function) { return function.time < std::chrono::seconds(1); });
    std::ranges::stable_sort(times, std::ranges::greater{}, &UnitTestBase::FunctionTime::time);

    QStringList slowest;
    for (const UnitTestBase::FunctionTime& function : std::as_const(times).first(std::min(times.size(), kMaxFunctions))) {
        slowest.append(QStringLiteral("%1 s %2").arg(function.time.count() / 1000.0, 0, 'f', 1).arg(function.name));
    }
    return slowest.join(QStringLiteral(", "));
}

int run(QStringView testName, const QString& outputFile, TestShard shard, const QStringList& functions, QIODevice* timings)
{
    const Registration* const registration = findTest(testName);
    if (!registration) {
        qCWarning(UnitTestLog) << "Unknown test" << testName;
        return 1;
    }

    QElapsedTimer testTimer;
    testTimer.start();

    // Clear debug messages before each test class
    TestDebug::clearMessages();
    const auto test = registration->create();
    test->setObjectName(registration->name);

    bool maxWarningsOk = false;
    const int configuredMaxWarnings = qEnvironmentVariableIntValue("QGC_TEST_MAXWARNINGS", &maxWarningsOk);
    const int maxWarnings = (maxWarningsOk && configuredMaxWarnings >= 0) ? configuredMaxWarnings : 1000;

    QStringList args;
    args << "*" << "-maxwarnings" << QString::number(maxWarnings);

    // Add JUnit XML output if configured
    if (!outputFile.isEmpty()) {
        args << "-o" << (testOutputFileName(outputFile, test->objectName(), shard) + QStringLiteral(",junitxml"));
    }

    if (shard.count > 0) {
        const QStringList shardFunctions = testFunctionNames(*registration->metaObject, shard);
        if (shardFunctions.isEmpty()) {
            qCWarning(UnitTestLog) << "Shard" << shard.index << "of" << shard.count << "selects no functions of" << test->objectName() << "- lower its SHARDS count";
            return 1;
        }
        args << shardFunctions;
    } else {
        args << functions;
    }

    const int failures = QTest::qExec(test.get(), args);
    // Not left to the end of the process, where the application it uses is gone
    UnitTest::deleteSharedQmlEngine();

    const qint64 elapsed = testTimer.elapsed();

    if (timings) {
        const auto& times = test->functionTimes();
        QJsonArray rows;
        for (const auto& function : times) {
            rows.append(QJsonObject{{"name", function.name}, {"elapsedMs", static_cast<qint64>(function.time.count())}});
        }
        QJsonObject suite{{"suite", registration->name}, {"shard", static_cast<int>(shard.index)}, {"elapsedMs", elapsed}, {"failures", failures}, {"rows", rows}};
        if (!times.isEmpty()) {
            suite.insert("setupMs", times.first().startedMs - testTimer.msecsSinceReference());
            suite.insert("teardownMs", qMax<qint64>(0, testTimer.msecsSinceReference() + elapsed - times.last().startedMs - times.last().time.count()));
        }
        const QByteArray line = QJsonDocument(suite).toJson(QJsonDocument::Compact) + '\n';
        if (timings->write(line) != line.size()) {
            qCWarning(UnitTestLog) << "Cannot write test timings:" << timings->errorString();
            return 1;
        }
    }

    // Printed as Qt Test's own lines are, last, where CTest keeps it of a passed test's output
    const QString slowest = slowestFunctions(test->functionTimes());
    if (!slowest.isEmpty()) {
        (void) std::fprintf(stdout, "Slowest: %s\n", qPrintable(slowest));
        (void) std::fflush(stdout);
    }

    if (failures != 0) {
        // Print failure details
        qCWarning(UnitTestLog) << "╭─────────────────────────────────────────────────────────────╮";
        qCWarning(UnitTestLog) << "│ FAILED:" << test->objectName();
        qCWarning(UnitTestLog) << "╰─────────────────────────────────────────────────────────────╯";

        // Print recent debug messages
        const QStringList& debugMsgs = TestDebug::recentMessages();
        if (!debugMsgs.isEmpty()) {
            qCWarning(UnitTestLog) << "Recent debug output:";
            for (const QString& msg : debugMsgs) {
                qCWarning(UnitTestLog) << "  " << msg;
            }
        }
    } else if (TestDebug::isVerbose()) {
        qCInfo(UnitTestLog) << "✓" << test->objectName() << QString("(%1ms)").arg(elapsed);
    }

    return failures;
}

}  // namespace UnitTestRunner
