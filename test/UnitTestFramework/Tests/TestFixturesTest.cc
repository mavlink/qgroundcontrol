#include "TestFixturesTest.h"

#include <cmath>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtNetwork/QNetworkRequest>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "FileFixtures.h"
#include "Fixtures/MockVehicleFixture.h"
#include "Fixtures/TestFixtures.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategoryManager.h"
#include "QGCMAVLink.h"
#include "SettingsManager.h"
#include "SignalEmitter.h"
#include "UnitTest.h"
#include "UnitTestCoords.h"
using namespace TestFixtures;

// ============================================================================
// Coordinate Fixtures Tests
// ============================================================================
void TestFixturesTest::_testCoordinateComparisons_data()
{
    QTest::addColumn<QGeoCoordinate>("actual");
    QTest::addColumn<QGeoCoordinate>("expected");
    QTest::addColumn<bool>("matches");

    const QGeoCoordinate origin = Coord::origin();
    QTest::newRow("invalid actual") << QGeoCoordinate() << origin << false;
    QTest::newRow("invalid expected") << origin << QGeoCoordinate() << false;
    QTest::newRow("both invalid") << QGeoCoordinate() << QGeoCoordinate() << false;
    QTest::newRow("within tolerance") << origin.atDistanceAndAzimuth(0.5, 0) << origin << true;
    QTest::newRow("outside tolerance") << origin.atDistanceAndAzimuth(2.0, 0) << origin << false;
}

void TestFixturesTest::_testCoordinateComparisons()
{
    QFETCH(QGeoCoordinate, actual);
    QFETCH(QGeoCoordinate, expected);
    QFETCH(bool, matches);

    QString message;
    QCOMPARE(QTest::compareCoords(actual, expected, 1.0, message), matches);
    if (!matches) {
        QEXPECT_FAIL("", "Coordinates must not compare equal", Continue);
    }
    QCOMPARE_COORDS(actual, expected, 1.0);
    if (!matches) {
        QEXPECT_FAIL("", "Coordinates must not compare equal", Continue);
    }
    QVERIFY_COORDS_NEAR(actual, expected, 1.0);
    if (matches) {
        QCOMPARE_COORDS(actual, expected, 0.0);
        QEXPECT_FAIL("", "Zero tolerance requires identical coordinates", Continue);
        QVERIFY_COORDS_NEAR(actual, expected, 0.0);
    }
}

void TestFixturesTest::_testCoordWaypointPath()
{
    const QGeoCoordinate start = Coord::zurich();
    // Test path generation
    const QList<QGeoCoordinate> path = Coord::waypointPath(start, 5, 100.0, 0.0);
    QCOMPARE(path.count(), 5);
    // First waypoint should be at start
    QVERIFY(start.distanceTo(path[0]) < 1.0);
    // Each subsequent waypoint should be ~100m from previous
    for (int i = 1; i < path.count(); ++i) {
        const double distance = path[i - 1].distanceTo(path[i]);
        QVERIFY2(distance > 95.0 && distance < 105.0, qPrintable(QString("Distance between waypoints %1 and %2 is %3m, expected ~100m").arg(i - 1).arg(i).arg(distance)));
    }
    // Test with different heading
    const QList<QGeoCoordinate> eastPath = Coord::waypointPath(start, 3, 200.0, 90.0);
    QCOMPARE(eastPath.count(), 3);
    // Path should go eastward (longitude increases)
    QVERIFY(eastPath[1].longitude() > eastPath[0].longitude());
    QVERIFY(eastPath[2].longitude() > eastPath[1].longitude());
}

// ============================================================================
// Temporary Folder Tests
// ============================================================================
void TestFixturesTest::_testTempFolder_data()
{
    // The folder of the first row must be gone in the second
    QTest::addColumn<bool>("first");
    QTest::newRow("first") << true;
    QTest::newRow("second") << false;
}

void TestFixturesTest::_testTempFolder()
{
    static QString firstFolder;
    QFETCH(bool, first);
    const QString path = writeTempFile(QStringLiteral("subdir/test.txt"), "File content");
    QCOMPARE(path, tempFilePath(QStringLiteral("subdir/test.txt")));
    QVERIFY(path.startsWith(tempDirPath()));
    QCOMPARE(TestFixtures::readFile(path), QByteArray("File content"));
    if (first) {
        firstFolder = tempDirPath();
    } else {
        QVERIFY(!firstFolder.isEmpty() && (firstFolder != tempDirPath()));
        QVERIFY(!QFile::exists(firstFolder));
    }
}

void TestFixturesTest::_testNetworkReplyFixture()
{
    const QByteArray body = R"({"ok":true})";
    NetworkReplyFixture reply(QUrl(QStringLiteral("https://example.com/api/v1/source")));
    reply.setHttpStatus(302);
    reply.setRedirectTarget(QUrl(QStringLiteral("../next")));
    reply.setNetworkError(QNetworkReply::ConnectionRefusedError, QStringLiteral("connection refused"));
    reply.setBody(body, QStringLiteral("application/json"));

    QCOMPARE(reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 302);
    QCOMPARE(reply.attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl(), QUrl(QStringLiteral("../next")));
    QCOMPARE(reply.error(), QNetworkReply::ConnectionRefusedError);
    QCOMPARE(reply.errorString(), QStringLiteral("connection refused"));
    QCOMPARE(reply.header(QNetworkRequest::ContentTypeHeader).toString(), QStringLiteral("application/json"));
    QCOMPARE(reply.header(QNetworkRequest::ContentLengthHeader).toLongLong(), static_cast<qint64>(body.size()));
    QCOMPARE(reply.readAll(), body);
}

void TestFixturesTest::_testSingleInstanceLockFixture()
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    QSKIP("Single-instance lock fixture is only relevant on desktop targets");
#else
    const QString key = QStringLiteral("SingleInstanceLockFixtureTest_%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));

    SingleInstanceLockFixture primary(key);
    QVERIFY(primary.isLocked());

    SingleInstanceLockFixture secondary(key, false);
    QVERIFY(!secondary.isLocked());
    QVERIFY(!secondary.tryAcquire());

    primary.release();
    QVERIFY(!primary.isLocked());

    QVERIFY(secondary.tryAcquire());
    QVERIFY(secondary.isLocked());
#endif
}

void TestFixturesTest::_testWaitForSignalCountHelper()
{
    TestFixturesSignalEmitter emitter;
    QSignalSpy spy(&emitter, &TestFixturesSignalEmitter::valueChanged);

    QTimer::singleShot(20, &emitter, [&emitter]() { emitter.emitValueChanged(1); });
    QTimer::singleShot(40, &emitter, [&emitter]() { emitter.emitValueChanged(2); });

    QVERIFY_SIGNAL_COUNT_WAIT(spy, 2, TestTimeout::mediumMs());
    QCOMPARE(spy.count(), 2);

    expectLogMessage("Test.UnitTest", QtWarningMsg, QRegularExpression(QStringLiteral("Timeout waiting for signal count")));
    QVERIFY(!UnitTest::waitForSignalCount(spy, 3, 100, QStringLiteral("valueChanged")));
    verifyExpectedLogMessage();
}

// ============================================================================
// UnitTest Isolation Tests
// ============================================================================
void TestFixturesTest::_testParameterIdentity()
{
    Fact first;
    Fact second;
    Fact replacement;
    first.setRawValue(1);
    const ParameterSnapshot saved({&first, &second});
    first.setRawValue(2);
    QVERIFY(!saved.restore({&first, &replacement}));
    QCOMPARE(first.rawValue().toInt(), 2);
    QVERIFY(saved.restore({&second, &first}));
    QCOMPARE(first.rawValue().toInt(), 1);
}

void TestFixturesTest::_testSettingsRestored_data()
{
    // Whichever row runs second sees what the first one left
    QTest::addColumn<int>("run");
    QTest::newRow("first") << 1;
    QTest::newRow("second") << 2;
}

void TestFixturesTest::_testSettingsRestored()
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    Fact* const firmwareClass = appSettings->offlineEditingFirmwareClass();
    QCOMPARE(firmwareClass->rawValue(), firmwareClass->rawDefaultValue());
    firmwareClass->setRawValue(QGCMAVLink::FirmwareClassArduPilot);
    QVERIFY(firmwareClass->rawValue() != firmwareClass->rawDefaultValue());

    // Set at boot, not to its default
    Fact* const savePath = appSettings->savePath();
    QVERIFY(savePath->rawValue() != savePath->rawDefaultValue());
    static const QVariant bootSavePath = savePath->rawValue();
    QCOMPARE(savePath->rawValue(), bootSavePath);
    savePath->setRawValue(QDir::tempPath());
}

void TestFixturesTest::_testLeftoversNameVehiclesAndLinks()
{
    QVERIFY(leftovers().isEmpty());

    MultiVehicleManager::instance()->init();
    const QPointer<MockLink> mockLink = MockLink::startNoInitialConnectMockLink();
    QVERIFY(mockLink);
    const auto disconnect = qScopeGuard([&mockLink] {
        if (mockLink) {
            mockLink->disconnect();
        }
    });
    QTRY_VERIFY_WITH_TIMEOUT(leftovers().contains(QStringLiteral("vehicle")), TestTimeout::longMs());
    QVERIFY(leftovers().contains(QStringLiteral("link")));
    // A link which a fixture keeps is not a leftover, and neither is its vehicle
    QCOMPARE(leftovers(mockLink), QString());
}

// ============================================================================
// LoggingCategoryFixture Tests
// ============================================================================
void TestFixturesTest::_testLoggingCategoryFixtureRestore()
{
    auto* const categories = QGCLoggingCategoryManager::instance();
    const QString category = QStringLiteral("Utilities.Timing.ScheduledTask");
    const bool original = categories->isCategoryEnabled(category);
    const auto restore = qScopeGuard([&] { categories->setCategoryEnabled(category, original); });
    // The fixture enables the category and leaves it as it found it, enabled or not.
    for (const bool enabled : {false, true}) {
        categories->setCategoryEnabled(category, enabled);
        {
            const LoggingCategoryFixture logging(category);
            QVERIFY(categories->isCategoryEnabled(category));
        }
        QCOMPARE(categories->isCategoryEnabled(category), enabled);
    }
}

UT_REGISTER_TEST(TestFixturesTest)
