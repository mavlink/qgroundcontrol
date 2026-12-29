#include "ADSBTest.h"

#include <QtCore/QRegularExpression>
#include <QtNetwork/QTcpServer>
#include <QtTest/QSignalSpy>

#include "ADSBTCPLink.h"
#include "ADSBVehicle.h"
#include "ADSBVehicleManager.h"
#include "ADSBVehicleManagerSettings.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "UnitTestMath.h"

void ADSBTest::_adsbVehicleTest()
{
    ADSB::VehicleInfo_t vehicleInfo;
    vehicleInfo.icaoAddress = 1;
    vehicleInfo.callsign = QStringLiteral("1");
    vehicleInfo.location = QGeoCoordinate(1., 1., 1.);
    vehicleInfo.heading = 1.;
    vehicleInfo.alert = false;
    vehicleInfo.availableFlags = ADSB::CallsignAvailable;
    ADSBVehicle* const adsbVehicle = new ADSBVehicle(vehicleInfo, this);
    QVERIFY(adsbVehicle != nullptr);
    QVERIFY(!adsbVehicle->expired());
    QCOMPARE(adsbVehicle->icaoAddress(), vehicleInfo.icaoAddress);
    QCOMPARE(adsbVehicle->callsign(), vehicleInfo.callsign);
    QCOMPARE_NE(adsbVehicle->coordinate(), vehicleInfo.location);
    ADSB::VehicleInfo_t vehicleInfo2;
    vehicleInfo2.icaoAddress = 2;
    vehicleInfo2.callsign = QStringLiteral("2");
    vehicleInfo2.location = QGeoCoordinate(2., 2.);
    vehicleInfo2.availableFlags = ADSB::CallsignAvailable | ADSB::LocationAvailable;
    expectLogMessage("ADSB.ADSBVehicle", QtWarningMsg, QRegularExpression(QStringLiteral("ICAO address mismatch")));
    adsbVehicle->update(vehicleInfo2);
    verifyExpectedLogMessage();
    QCOMPARE_NE(adsbVehicle->callsign(), vehicleInfo2.callsign);
    QCOMPARE_NE(adsbVehicle->coordinate(), vehicleInfo2.location);
    vehicleInfo2.icaoAddress = 1;
    // Rapid updates are throttled and dropped
    adsbVehicle->update(vehicleInfo2);
    QCOMPARE_NE(adsbVehicle->callsign(), vehicleInfo2.callsign);
    QCOMPARE_NE(adsbVehicle->coordinate(), vehicleInfo2.location);
    QVERIFY(!adsbVehicle->expired());
    // Bypass the update throttle
    adsbVehicle->_lastPropertyUpdateTimer.invalidate();
    adsbVehicle->update(vehicleInfo2);
    QCOMPARE(adsbVehicle->callsign(), vehicleInfo2.callsign);
    QCOMPARE(adsbVehicle->coordinate(), vehicleInfo2.location);
}

void ADSBTest::_connectTcpLink(QTcpServer& server, ADSBTCPLink*& adsbLink, QTcpSocket*& clientSocket)
{
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    adsbLink = new ADSBTCPLink(QStringLiteral("127.0.0.1"), server.serverPort(), this);
    QVERIFY(adsbLink->init());
    QVERIFY(server.waitForNewConnection(TestTimeout::mediumMs()));
    clientSocket = server.nextPendingConnection();
    QVERIFY(clientSocket);
}

void ADSBTest::_adsbTcpLinkTest()
{
    QTcpServer server;
    ADSBTCPLink* adsbLink = nullptr;
    QTcpSocket* clientSocket = nullptr;
    QVERIFY_NO_FAILURE(_connectTcpLink(server, adsbLink, clientSocket));
    QSignalSpy spy(adsbLink, &ADSBTCPLink::adsbVehicleUpdate);
    // Send valid SBS-1 BaseStation format messages (MSG type 3 has lat/lon)
    // Field 19 (alert) must be a valid integer for _parseAndEmitLocation to emit
    const QByteArray message("MSG,3,1,1,4840D6,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,35000,,,47.0,-122.0,,,,0,,0\n");
    for (uint8_t i = 0; i < 50; i++) {
        clientSocket->write(message);
    }
    clientSocket->flush();
    clientSocket->waitForBytesWritten(TestTimeout::shortMs());
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    QVERIFY(spy.count() > 0);
}

void ADSBTest::_adsbTcpLinkAltitudeAboveSeaLevelTest()
{
    QTcpServer server;
    ADSBTCPLink* adsbLink = nullptr;
    QTcpSocket* clientSocket = nullptr;
    QVERIFY_NO_FAILURE(_connectTcpLink(server, adsbLink, clientSocket));
    QSignalSpy spy(adsbLink, &ADSBTCPLink::adsbVehicleUpdate);

    // The same altitude, barometric and then as a height above the ellipsoid
    clientSocket->write("MSG,3,1,1,4840D6,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,1000,,,47.0,8.0,,,,0,,0\n");
    clientSocket->write("MSG,3,1,1,4840D6,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,1000H,,,47.0,8.0,,,,0,,0\n");
    QVERIFY_SIGNAL_COUNT_WAIT(spy, 2, TestTimeout::mediumMs());

    const auto altitude = [&spy](int index) { return spy.at(index).at(0).value<ADSB::VehicleInfo_t>().location.altitude(); };
    QCOMPARE_FUZZY(altitude(0), 304.8, 0.01);
    QCOMPARE_FUZZY(altitude(1), 304.8 - 48.38, 0.1);
}

void ADSBTest::_adsbTcpLinkRejectsNullHostTest()
{
    ADSBTCPLink* const adsbLink = new ADSBTCPLink(QString(), 30003, this);
    QVERIFY(adsbLink);
    QVERIFY(!adsbLink->init());
}

void ADSBTest::_adsbTcpLinkIgnoresInvalidMessagesTest()
{
    QTcpServer server;
    ADSBTCPLink* adsbLink = nullptr;
    QTcpSocket* clientSocket = nullptr;
    QVERIFY_NO_FAILURE(_connectTcpLink(server, adsbLink, clientSocket));
    QSignalSpy spy(adsbLink, &ADSBTCPLink::adsbVehicleUpdate);

    const QByteArray invalidNotMsg("NOT,3,1,1,4840D6,1,2024/01/01,12:00:00.000\n");
    const QByteArray invalidType("MSG,9,1,1,4840D6,1,2024/01/01,12:00:00.000\n");
    const QByteArray invalidIcao("MSG,3,1,1,ZZZZZZ,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,35000,,,47.0,-122.0,,,,0,,0\n");
    const QByteArray zeroLatLon("MSG,3,1,1,4840D6,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,35000,,,0,0,,,,0,,0\n");
    // Lines are parsed in order, so the trailing valid line's update follows any for the invalid ones
    const QByteArray validTrailer("MSG,3,1,1,4840D6,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,35000,,,47.0,-122.0,,,,0,,0\n");
    clientSocket->write(invalidNotMsg);
    clientSocket->write(invalidType);
    clientSocket->write(invalidIcao);
    clientSocket->write(zeroLatLon);
    clientSocket->write(validTrailer);
    clientSocket->flush();
    clientSocket->waitForBytesWritten(TestTimeout::shortMs());

    QVERIFY_SIGNAL_COUNT_WAIT(spy, 1, TestTimeout::mediumMs());
    QCOMPARE(spy.count(), 1);
    const ADSB::VehicleInfo_t vehicleInfo = spy.first().at(0).value<ADSB::VehicleInfo_t>();
    QCOMPARE(vehicleInfo.location.latitude(), 47.0);
    QCOMPARE(vehicleInfo.location.longitude(), -122.0);
}

void ADSBTest::_adsbTcpLinkCallsignMessageTest()
{
    QTcpServer server;
    ADSBTCPLink* adsbLink = nullptr;
    QTcpSocket* clientSocket = nullptr;
    QVERIFY_NO_FAILURE(_connectTcpLink(server, adsbLink, clientSocket));
    QSignalSpy spy(adsbLink, &ADSBTCPLink::adsbVehicleUpdate);

    const QByteArray callsignMessage("MSG,1,1,1,ABCDEF,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,CALL123,,,,,,,,,,\n");
    clientSocket->write(callsignMessage);
    clientSocket->flush();
    clientSocket->waitForBytesWritten(TestTimeout::shortMs());

    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    QCOMPARE(spy.count(), 1);
    const ADSB::VehicleInfo_t vehicleInfo = spy.takeFirst().at(0).value<ADSB::VehicleInfo_t>();
    QCOMPARE(vehicleInfo.icaoAddress, static_cast<uint32_t>(0xABCDEF));
    QCOMPARE(vehicleInfo.callsign, QStringLiteral("CALL123"));
    QVERIFY(vehicleInfo.availableFlags.testFlag(ADSB::CallsignAvailable));
}

void ADSBTest::_adsbVehicleManagerTest()
{
    ADSBVehicleManager* const manager = ADSBVehicleManager::instance();
    QVERIFY(manager);
    QVERIFY(manager->adsbVehicles());

    // Capture initial count - singleton may have vehicles from previous tests
    const int initialCount = manager->adsbVehicles()->count();

    // Use unique ICAO address to ensure we add a new vehicle
    ADSB::VehicleInfo_t vehicleInfo;
    vehicleInfo.icaoAddress = 0xDEADBEEF;
    vehicleInfo.callsign = QStringLiteral("TEST1");
    vehicleInfo.location = QGeoCoordinate(1., 1., 1.);
    vehicleInfo.heading = 1.;
    vehicleInfo.alert = false;
    vehicleInfo.availableFlags = ADSB::LocationAvailable;
    manager->adsbVehicleUpdate(vehicleInfo);
    QCOMPARE(manager->adsbVehicles()->count(), initialCount + 1);
}

void ADSBTest::_adsbVehicleManagerExpirationTest()
{
    ADSBVehicleManager* const manager = ADSBVehicleManager::instance();
    QVERIFY(manager);

    const int initialCount = manager->adsbVehicles()->count();

    ADSB::VehicleInfo_t vehicleInfo;
    vehicleInfo.icaoAddress = 0xFEEDFACE;
    vehicleInfo.location = QGeoCoordinate(1., 1., 1.);
    vehicleInfo.availableFlags = ADSB::LocationAvailable;
    manager->adsbVehicleUpdate(vehicleInfo);
    QCOMPARE(manager->adsbVehicles()->count(), initialCount + 1);

    ADSBVehicle* adsbVehicle = nullptr;
    for (int i = 0; i < manager->adsbVehicles()->count(); i++) {
        ADSBVehicle* const candidate = manager->adsbVehicles()->value<ADSBVehicle*>(i);
        if (candidate->icaoAddress() == vehicleInfo.icaoAddress) {
            adsbVehicle = candidate;
            break;
        }
    }
    QVERIFY(adsbVehicle);
    QVERIFY(!adsbVehicle->expired());

    // Force expiration. The always-running cleanup timer must remove the vehicle even though
    // no tcp link is active (regression test: mavlink-sourced vehicles previously never expired).
    adsbVehicle->_lastUpdateTimer.invalidate();
    QVERIFY(adsbVehicle->expired());
    QTRY_COMPARE_WITH_TIMEOUT(manager->adsbVehicles()->count(), initialCount, TestTimeout::mediumMs());

    // The vehicle must also be gone from the icao map: re-adding it must create a new entry
    manager->adsbVehicleUpdate(vehicleInfo);
    QCOMPARE(manager->adsbVehicles()->count(), initialCount + 1);
}

void ADSBTest::_adsbVehicleManagerStartStopTest()
{
    QTcpServer* const server = new QTcpServer(this);
    QVERIFY(server);
    QVERIFY(server->listen(QHostAddress::LocalHost, 0));
    const quint16 serverPort = server->serverPort();
    QVERIFY(serverPort > 0);

    ADSBVehicleManager* const manager = ADSBVehicleManager::instance();
    QVERIFY(manager);

    // Settings facts are not reset between test functions, so restore whatever we mutate
    ADSBVehicleManagerSettings* const settings = SettingsManager::instance()->adsbVehicleManagerSettings();
    // Host and port are restored before enabled, so a restart uses them rather than the test's ephemeral server

    // Force a disable->enable transition so the start is deterministic even if a prior test
    // left the connection enabled
    settings->adsbServerConnectEnabled()->setRawValue(false);
    settings->adsbServerHostAddress()->setRawValue(QStringLiteral("127.0.0.1"));
    settings->adsbServerPort()->setRawValue(serverPort);
    settings->adsbServerConnectEnabled()->setRawValue(true);

    bool timeout = false;
    QVERIFY(server->waitForNewConnection(TestTimeout::mediumMs(), &timeout));
    QVERIFY(!timeout);
    QTcpSocket* const clientSocket = server->nextPendingConnection();
    QVERIFY(clientSocket != nullptr);

    const int initialCount = manager->adsbVehicles()->count();
    const QByteArray message("MSG,3,1,1,4840D7,1,2024/01/01,12:00:00.000,2024/01/01,12:00:00.000,,35000,,,47.0,-122.0,,,,0,,0\n");
    clientSocket->write(message);
    clientSocket->flush();
    (void) clientSocket->waitForBytesWritten(TestTimeout::shortMs());
    QTRY_COMPARE_WITH_TIMEOUT(manager->adsbVehicles()->count(), initialCount + 1, TestTimeout::mediumMs());

    // Disabling stops the worker thread and clears all vehicles
    settings->adsbServerConnectEnabled()->setRawValue(false);
    QCOMPARE(manager->adsbVehicles()->count(), 0);

    // The link must be restartable after a stop
    settings->adsbServerConnectEnabled()->setRawValue(true);
    QVERIFY(server->waitForNewConnection(TestTimeout::mediumMs(), &timeout));
    QVERIFY(!timeout);

    settings->adsbServerConnectEnabled()->setRawValue(false);
    server->close();
}

UT_REGISTER_TEST(ADSBTest)
