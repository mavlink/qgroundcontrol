#include "TestBaseClassesTest.h"

#include <cstdlib>

#include <QtCore/QRegularExpression>
#include <QtTest/QTest>

#include "LinkManager.h"
#include "MissionController.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "RemoteIDManager.h"
#include "UnitTest.h"
#include "UnitTestLabels.h"
#include "UnitTestList.h"
#include "UnitTestRunner.h"
#include "Vehicle.h"

void TestBaseClassesTest::_testVehicleTestDerived()
{
    SimpleVehicleTest vehicleTest;
    QVERIFY_NO_FAILURE(vehicleTest.doInit());
    QVERIFY2(vehicleTest.wasInitCalled(), "init() should have been called");
    QVERIFY2(vehicleTest.hadVehicle(), "Vehicle should have been connected during init");
    Vehicle* const connected = vehicleTest.vehicle();
    QVERIFY(connected);
    QVERIFY(vehicleTest.mockLink());
    QCOMPARE(vehicleTest.autopilotType(), MAV_AUTOPILOT_PX4);

    // Exercise the fixture's headless GPS warning policy even when the test finishes before the first Remote ID tick.
    QVERIFY(QMetaObject::invokeMethod(connected->remoteIDManager(), "_sendMessages", Qt::DirectConnection));

    // What the dump of a failed test says about the vehicle
    connected->sendMavCommand(connected->defaultComponentId(), MockLink::MAV_CMD_MOCKLINK_NO_RESPONSE, false /* showError */);
    const QString context = vehicleTest.doFailureContextSummary();
    for (const QString& expected : {QStringLiteral("(active): initialConnect=complete parametersReady="), QStringLiteral("pending command: "), QStringLiteral("ackDueInMs="),
                                    QStringLiteral("Recent MockLink messages: ")}) {
        QVERIFY2(context.contains(expected), qPrintable(context));
    }
    QVERIFY_NO_FAILURE(vehicleTest.doCleanup());
    QVERIFY(vehicleTest.wasCleanupCalled());
    QVERIFY(!vehicleTest.vehicle());
}

void TestBaseClassesTest::_testOfflineMissionTestDerived()
{
    SimpleOfflineMissionTest offlineTest;
    // Initialize using public wrapper
    offlineTest.doInit();
    // Should have mission controller without vehicle
    QVERIFY(offlineTest.hasMissionController());
    QVERIFY(offlineTest.planController() != nullptr);
    QVERIFY(offlineTest.missionController() != nullptr);
    // Should be able to add mission items offline
    MissionController* mc = offlineTest.missionController();
    QVERIFY(mc->visualItems() != nullptr);
    // Initial state: just home/settings item
    const int initialCount = mc->visualItems()->count();
    QVERIFY(initialCount >= 1);
    // Cleanup using public wrapper
    offlineTest.doCleanup();
}

void TestBaseClassesTest::_testCommsTestDerived()
{
    SimpleCommsTest commsTest;
    // Initialize using public wrapper
    commsTest.doInit();
    // Should have link manager
    QVERIFY(commsTest.hasLinkManager());
    QVERIFY(commsTest.linkManager() != nullptr);
    // Should start with no links
    QCOMPARE(commsTest.linkManager()->links().count(), 0);
    // Create a mock link using public wrapper
    SharedLinkInterfacePtr link = commsTest.doCreateMockLink("TestLink1");
    QVERIFY(link != nullptr);
    QCOMPARE(commsTest.linkManager()->links().count(), 1);
    // Wait for vehicle using public wrapper
    Vehicle* vehicle = commsTest.doWaitForVehicleConnect(TestTimeout::longMs());
    QVERIFY(vehicle != nullptr);
    // Disconnecting mid-connect fails the in-flight component metadata request
    QVERIFY_TRUE_WAIT(vehicle->isInitialConnectComplete(), TestTimeout::longMs());
    // Cleanup disconnects all
    commsTest.doCleanup();
    QCOMPARE(commsTest.linkManager()->links().count(), 0);
}

void TestBaseClassesTest::_testTestFunctionNamesAndShards()
{
    // Matches the slots QTest runs: init/cleanup and other non-private slots are excluded
    const QStringList all = {
        QStringLiteral("_testVehicleTestDerived"),         QStringLiteral("_testOfflineMissionTestDerived"), QStringLiteral("_testCommsTestDerived"),
        QStringLiteral("_testTestFunctionNamesAndShards"), QStringLiteral("_testTestOutputFileName"),        QStringLiteral("_testSlowestFunctions"),
        QStringLiteral("_testLightweightSelection"),       QStringLiteral("_testNothingToRunFails"),         QStringLiteral("_testLabelsMatchCTest"),
        QStringLiteral("_testFunctionSelection"),
    };
    QCOMPARE(UnitTestRunner::testFunctionNames(objectName()), all);
    QCOMPARE(UnitTestRunner::testFunctionNames(*metaObject()), all);

    // Shards take every count-th function, so together they cover every function exactly once
    QCOMPARE(UnitTestRunner::testFunctionNames(*metaObject(), TestShard{1, 3}), QStringList({all.at(0), all.at(3), all.at(6), all.at(9)}));
    QCOMPARE(UnitTestRunner::testFunctionNames(*metaObject(), TestShard{2, 3}), QStringList({all.at(1), all.at(4), all.at(7)}));
    QCOMPARE(UnitTestRunner::testFunctionNames(*metaObject(), TestShard{3, 3}), QStringList({all.at(2), all.at(5), all.at(8)}));
    QVERIFY(UnitTestRunner::testFunctionNames(*metaObject(), TestShard{11, 11}).isEmpty());

    // The measured slots tie at 8 ms on each side. New slots break the tie in declaration order.
    const QMetaObject& timed = TimedShardFixture::staticMetaObject;
    QCOMPARE(UnitTestRunner::testFunctionNames(timed, {1, 2}), QStringList({QStringLiteral("first"), QStringLiteral("longest")}));
    QCOMPARE(UnitTestRunner::testFunctionNames(timed, {2, 2}), QStringList({QStringLiteral("medium"), QStringLiteral("shorter"), QStringLiteral("last")}));
    QStringList functions = UnitTestRunner::testFunctionNames(timed);
    functions.sort();
    for (uint count = 1; count <= functions.size(); ++count) {
        QStringList combined;
        for (uint index = 1; index <= count; ++index) {
            const QStringList shard = UnitTestRunner::testFunctionNames(timed, {index, count});
            QVERIFY(!shard.isEmpty());
            combined.append(shard);
        }
        combined.sort();
        QCOMPARE(combined, functions);
    }
}

void TestBaseClassesTest::_testTestOutputFileName()
{
    const QString test = QStringLiteral("MyTest");
    QCOMPARE(UnitTestRunner::testOutputFileName(QStringLiteral("out/results.xml"), test), QStringLiteral("out/results-MyTest.xml"));
    QCOMPARE(UnitTestRunner::testOutputFileName(QStringLiteral("out/results"), test), QStringLiteral("out/results-MyTest.xml"));
    // Parallel shards given the same output path must not overwrite each other's reports
    QCOMPARE(UnitTestRunner::testOutputFileName(QStringLiteral("out/results.xml"), test, TestShard{2, 3}), QStringLiteral("out/results-MyTest.2.xml"));
    QCOMPARE(UnitTestRunner::testOutputFileName(QStringLiteral("out/results"), test, TestShard{3, 3}), QStringLiteral("out/results-MyTest.3.xml"));
}

void TestBaseClassesTest::_testSlowestFunctions()
{
    using namespace std::chrono_literals;
    QCOMPARE(UnitTestRunner::slowestFunctions({}), QString());
    QCOMPARE(UnitTestRunner::slowestFunctions({{QStringLiteral("_quick"), 999ms}}), QString());
    QCOMPARE(UnitTestRunner::slowestFunctions(
                 {{QStringLiteral("_c"), 1s}, {QStringLiteral("_quick"), 10ms}, {QStringLiteral("_a [row]"), 21440ms}, {QStringLiteral("_d"), 1s}, {QStringLiteral("_b"), 3s}}),
             QStringLiteral("21.4 s _a [row], 3.0 s _b, 1.0 s _c"));
}

void TestBaseClassesTest::_testLightweightSelection()
{
    QCOMPARE(_appAtConstruction, QCoreApplication::instance());
    QGCCommandLineParser::CommandLineParseResult args;
    args.listTests = true;
    QVERIFY(QGCUnitTest::canRunLightweight(args));
    args.listTests = false;
    args.runningUnitTests = true;
    QVERIFY(!QGCUnitTest::canRunLightweight(args));
    args.unitTests = {QStringLiteral("MultiSignalSpyTest"), QStringLiteral("GeoTest::_anyFunction:row")};
    QVERIFY(QGCUnitTest::canRunLightweight(args));
    args.onscreen = true;
    QVERIFY(!QGCUnitTest::canRunLightweight(args));
    args.onscreen = false;
    args.unitTests.append(objectName());
    QVERIFY(!QGCUnitTest::canRunLightweight(args));
    args.unitTests.last() = QStringLiteral("UnregisteredTest");
    QVERIFY(!QGCUnitTest::canRunLightweight(args));
    args.listTests = true;
    QVERIFY(QGCUnitTest::canRunLightweight(args));
}

void TestBaseClassesTest::_testNothingToRunFails()
{
    const auto expectWarnings = [this](const QStringList& patterns) {
        for (const QString& pattern : patterns) {
            expectLogMessage("Test.UnitTestList", QtWarningMsg, QRegularExpression(pattern));
        }
    };

    expectWarnings({QStringLiteral("^Unknown test.*UnregisteredTest"), QStringLiteral("^Available tests")});
    QCOMPARE(QGCUnitTest::runTests({QStringLiteral("UnregisteredTest")}), EXIT_FAILURE);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    expectWarnings({QStringLiteral("^No tests match the labels.*UnusedLabel")});
    QCOMPARE(QGCUnitTest::runTests({}, 1, {}, {QStringLiteral("UnusedLabel")}), EXIT_FAILURE);
    verifyExpectedLogMessage();

    QGCCommandLineParser::CommandLineParseResult args;
    args.runningUnitTests = true;
    args.labelFilter = QStringLiteral("UnusedLabel");
    expectWarnings({QStringLiteral("^Invalid label.*UnusedLabel"), QStringLiteral("^Available labels")});
    QCOMPARE(QGCUnitTest::handleTestOptions(args), EXIT_FAILURE);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

void TestBaseClassesTest::_testLabelsMatchCTest()
{
    QCOMPARE(QGCUnitTest::testLabels().value(objectName()), QStringList{QStringLiteral("Unit")});
    QVERIFY(UnitTestRunner::registeredTests({QStringLiteral("Vehicle"), QStringLiteral("unit")}).contains(objectName()));
    QVERIFY(!UnitTestRunner::registeredTests({QStringLiteral("Vehicle")}).contains(objectName()));

    // CI runs what CTest knows. A suite that only UT_REGISTER_TEST knows would never run there.
    const QStringList registered = UnitTestRunner::registeredTests();
    const QStringList standalone = UnitTestRunner::standaloneTests();
    // Those run only when named
    const QStringList selected = QGCUnitTest::selectedTestNames({}, {});
    QCOMPARE(selected.size(), registered.size() - standalone.size());
    for (const QString& name : standalone) {
        QVERIFY2(!selected.contains(name), qPrintable(name));
        QCOMPARE(QGCUnitTest::selectedTestNames({name}, {}), QStringList{name});
    }
    for (const QString& name : registered) {
        QVERIFY2(standalone.contains(name) || !QGCUnitTest::testLabels().value(name).isEmpty(), qPrintable(QStringLiteral("%1 has no add_qgc_test() with LABELS").arg(name)));
    }
}

void TestBaseClassesTest::_testFunctionSelection()
{
    const QString suite = objectName();
    const QString function = suite + QStringLiteral("::_testFunctionSelection");
    const QStringList valid = {suite, function, function + QStringLiteral(":any::row"), QStringLiteral("GeoTest")};
    QCOMPARE(QGCUnitTest::validateTestNames(valid), QStringList());
    // One run of the suite, and none of those the label filter would add
    QCOMPARE(QGCUnitTest::selectedTestNames(valid, {QStringLiteral("Vehicle")}), QStringList({suite, QStringLiteral("GeoTest")}));

    const QStringList invalid = {
        suite + QStringLiteral("::"),
        suite + QStringLiteral("::_unknown"),
        suite + QStringLiteral("::_unknown:row"),
        suite + QStringLiteral("::init"),
        QStringLiteral("UnregisteredTest::_testFunctionSelection"),
    };
    QCOMPARE(QGCUnitTest::validateTestNames(invalid), invalid);

    expectLogMessage("Test.UnitTestList", QtWarningMsg, QRegularExpression(QStringLiteral("^Unknown test.*::_unknown")));
    expectLogMessage("Test.UnitTestList", QtWarningMsg, QRegularExpression(QStringLiteral("^Functions of.*_testFunctionSelection")));
    QCOMPARE(QGCUnitTest::runTests({invalid.at(1)}), EXIT_FAILURE);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
}

UT_REGISTER_TEST(TestBaseClassesTest)
