#include "SetHomeTest.h"

#include <optional>

#include <QtCore/QBuffer>
#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSignalBlocker>
#include <QtGui/QImage>
#include <QtPositioning/QGeoCoordinate>
#include <QtPositioning/QGeoPositionInfo>
#include <QtTest/QSignalSpy>

#include "BaseClasses/TerrainTest.h"
#include "Fixtures/RAIIFixtures.h"
#include "FlyViewSettings.h"
#include "GPSManager.h"
#include "ManualScheduler.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "PositionManager.h"
#include "QGCMapEngine.h"
#include "SettingsManager.h"
#include "Support/GPSTestHelpers.h"
#include "TerrainElevation.h"
#include "TerrainQueryCoordinator.h"
#include "Vehicle.h"

namespace {

enum class PendingCommandOutcome
{
    Accepted,
    Disconnected,
    Timeout,
    TimeoutDuringLookup,
};

enum class HomeUpdateScenario
{
    LatestFix,
    ReturnToStart,
    Expire,
    Disable,
    ManualHome,
};

}  // namespace

void SetHomeTest::_verifySetHomeCommandInt(const QGeoCoordinate& coord, double amslAltitude)
{
    _verifySetHomeCommandInt(mockLink(), coord, amslAltitude);
}

void SetHomeTest::_verifySetHomeCommandInt(MockLink* link, const QGeoCoordinate& coord, double amslAltitude)
{
    QVERIFY_TRUE_WAIT(link->receivedMavCommandCount(MAV_CMD_DO_SET_HOME) >= 1, TestTimeout::longMs());

    mavlink_message_t message{};
    QVERIFY(link->lastReceivedMavCommand(MAV_CMD_DO_SET_HOME, message));
    QCOMPARE(message.msgid, static_cast<uint32_t>(MAVLINK_MSG_ID_COMMAND_INT));
    mavlink_command_int_t command{};
    mavlink_msg_command_int_decode(&message, &command);
    QCOMPARE(command.command, static_cast<uint16_t>(MAV_CMD_DO_SET_HOME));
    QCOMPARE(command.frame, static_cast<uint8_t>(MAV_FRAME_GLOBAL));
    QCOMPARE(command.param1, 0.0f);  // use the location in the command, not the current position
    QVERIFY(qIsNaN(command.param4));
    QCOMPARE(command.x, static_cast<int32_t>(coord.latitude() * 1e7));
    QCOMPARE(command.y, static_cast<int32_t>(coord.longitude() * 1e7));
    QCOMPARE(command.z, static_cast<float>(amslAltitude));
}

void SetHomeTest::_verifySetHomeCommandLong(const QGeoCoordinate& coord, double amslAltitude)
{
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME) == 1, TestTimeout::mediumMs());
    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavCommand(MAV_CMD_DO_SET_HOME, message));
    QCOMPARE(message.msgid, static_cast<uint32_t>(MAVLINK_MSG_ID_COMMAND_LONG));
    mavlink_command_long_t command{};
    mavlink_msg_command_long_decode(&message, &command);
    QCOMPARE(command.command, static_cast<uint16_t>(MAV_CMD_DO_SET_HOME));
    QCOMPARE(command.param1, 0.0f);
    QVERIFY(qIsNaN(command.param4));
    QCOMPARE(command.param5, static_cast<float>(coord.latitude()));
    QCOMPARE(command.param6, static_cast<float>(coord.longitude()));
    QCOMPARE(command.param7, static_cast<float>(amslAltitude));
}

void SetHomeTest::_setHomeHereSendsCommandInt()
{
    _connectMockLink();
    QVERIFY(vehicle());

    // Unit tests serve synthetic terrain, so the home altitude is the region's known elevation
    const QGeoCoordinate homeCoord = UnitTestTerrainData::flat10Region.center();

    mockLink()->clearReceivedMavCommandCounts();
    vehicle()->doSetHome(homeCoord);
    _verifySetHomeCommandInt(homeCoord, UnitTestTerrainData::Flat10Region::amslElevation);
}

void SetHomeTest::_setHomeHereReplacesPendingTerrainQuery()
{
    _connectMockLinkNoInitialConnectSequence();
    QVERIFY(vehicle());
    QVERIFY(!(vehicle()->capabilityBits() & MAV_PROTOCOL_CAPABILITY_COMMAND_INT));

    QGeoCoordinate latest = UnitTestTerrainData::flat10Region.center();
    latest.setAltitude(525);
    // MockLink rejects the legacy format. Manual commands must still report that error to the user.
    expectAppMessage(QRegularExpression(QStringLiteral("MAV_CMD_DO_SET_HOME.*not supported")));
    vehicle()->doSetHome(latest.atDistanceAndAzimuth(50, 90));
    vehicle()->doSetHome(latest);
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME) == 1, TestTimeout::mediumMs());

    // An unrelated COMMAND_LONG can arrive before the test inspects the home command.
    vehicle()->sendMavCommand(vehicle()->defaultComponentId(), MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED, false /* showError */);
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED) == 1, TestTimeout::mediumMs());
    _verifySetHomeCommandLong(latest, UnitTestTerrainData::Flat10Region::amslElevation);
    QVERIFY_TRUE_WAIT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
}

void SetHomeTest::_manualHomeWaitsForCommand_data()
{
    QTest::addColumn<PendingCommandOutcome>("outcome");
    QTest::newRow("terrain-before-ack") << PendingCommandOutcome::Accepted;
    QTest::newRow("disconnect-before-ack") << PendingCommandOutcome::Disconnected;
    QTest::newRow("terrain-before-timeout") << PendingCommandOutcome::Timeout;
    QTest::newRow("timeout-before-terrain") << PendingCommandOutcome::TimeoutDuringLookup;
}

void SetHomeTest::_manualHomeWaitsForCommand()
{
    QFETCH(PendingCommandOutcome, outcome);
    _connectMockLink();
    QVERIFY(vehicle());
    QVERIFY_TRUE_WAIT(vehicle()->coordinate().isValid() && vehicle()->homePosition().isValid(), TestTimeout::mediumMs());
    const auto latest = UnitTestTerrainData::flat10Region.center();
    // Keep terrain I/O out of the real command timeout window.
    QTRY_VERIFY_WITH_TIMEOUT(TerrainElevation::instance()->heightsIfLoaded({latest}).has_value(), TestTimeout::mediumMs());
    TestFixtures::SettingsFixture settings;
    Fact* const enabled = SettingsManager::instance()->flyViewSettings()->updateHomePosition();
    settings.setFactValue(enabled, true);
    const bool waitForTimeout = outcome == PendingCommandOutcome::Timeout;
    const TestFixtures::MavCommandAckTimeoutFixture timeout(waitForTimeout ? TestFixtures::MavCommandAckTimeoutFixture::kDefaultTimeoutMs : TestTimeout::longMs());
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*GPSManager::instance()->positionManager(), source);
    QGeoPositionInfo fix(QGeoCoordinate(47, 8), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    {
        const QSignalBlocker block(mockLink());
        source.publish(fix);
    }
    QVERIFY(vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME));

    auto* const terrain = vehicle()->findChild<TerrainQueryCoordinator*>();
    QVERIFY(terrain);
    QSignalSpy ready(terrain, &TerrainQueryCoordinator::homeAltitudeReady);
    if (waitForTimeout || outcome == PendingCommandOutcome::TimeoutDuringLookup) {
        if (waitForTimeout) {
            expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression(QStringLiteral("Giving up sending command after max retries: MAV_CMD_DO_SET_HOME")));
        }
        expectAppMessage(QRegularExpression(QStringLiteral("Set Home not sent.*timed out")));
        vehicle()->doSetHome(latest);
        if (waitForTimeout) {
            QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, TestTimeout::mediumMs());
            QVERIFY_TRUE_WAIT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME), TestTimeout::mediumMs());
            verifyExpectedLogMessage();
        } else {
            // Deliver the timeout before the queued terrain callback can run.
            emit vehicle()
                -> mavCommandResult(vehicle()->id(), vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME, MAV_RESULT_FAILED, Vehicle::MavCmdResultFailureNoResponseToCommand);
        }
        verifyExpectedLogMessage();
        mockLink()->sendUnexpectedCommandAck(MAV_CMD_DO_SET_HOME, MAV_RESULT_ACCEPTED);
        GPSTest::deliverQueuedCalls();
        QCOMPARE(ready.size(), waitForTimeout ? 1 : 0);
        QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 0);
        QVERIFY(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME));
        vehicle()->doSetHome(latest);
        _verifySetHomeCommandInt(latest, UnitTestTerrainData::Flat10Region::amslElevation);
        return;
    }
    vehicle()->doSetHome(latest.atDistanceAndAzimuth(50, 90));
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, TestTimeout::mediumMs());
    vehicle()->doSetHome(latest);
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 2, TestTimeout::mediumMs());
    fix.setCoordinate(QGeoCoordinate(47.1, 8.1));
    source.publish(fix);
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 0);
    if (outcome == PendingCommandOutcome::Disconnected) {
        const QPointer<Vehicle> previous = vehicle();
        _disconnectMockLink();
        QTRY_VERIFY_WITH_TIMEOUT(!previous, TestTimeout::mediumMs());
        enabled->setRawValue(false);
        _connectMockLink();
        QVERIFY(vehicle());
        QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 0);
        return;
    }
    mockLink()->sendUnexpectedCommandAck(MAV_CMD_DO_SET_HOME, MAV_RESULT_ACCEPTED);
    QVERIFY(vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME));
    _verifySetHomeCommandInt(latest, UnitTestTerrainData::Flat10Region::amslElevation);
    QVERIFY_TRUE_WAIT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME), TestTimeout::mediumMs());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 1);
}

void SetHomeTest::_manualHomeInvalidTerrain_data()
{
    QTest::addColumn<QGeoCoordinate>("coord");
    QTest::addColumn<bool>("outsideCoverage");
    QTest::newRow("unavailable") << QGeoCoordinate(86, 10) << true;
    QTest::newRow("out-of-range") << QGeoCoordinate(23.456, 78.912) << false;
}

void SetHomeTest::_manualHomeInvalidTerrain()
{
    QFETCH(QGeoCoordinate, coord);
    QFETCH(bool, outsideCoverage);
    _connectMockLink();
    QVERIFY(vehicle());
    if (outsideCoverage) {
        expectAppMessage(QRegularExpression(QStringLiteral("Set Home failed, terrain data not available")));
    } else {
        // A white Terrarium tile decodes to almost 32768 m, well outside the home altitude range.
        QImage image(TerrainTile::kSizePixels, TerrainTile::kSizePixels, QImage::Format_RGB888);
        image.fill(Qt::white);
        QBuffer png;
        QVERIFY(png.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&png, "PNG"));
        const auto sample = TerrainSample::at(coord);
        QVERIFY(sample);
        QGCMapEngine::cacheTile(QStringLiteral("QGC Terrain"), sample->tile().x, sample->tile().y, TerrainTile::kZoom, png.data(), QStringLiteral("png"));
        std::optional<TerrainHeights> loaded;
        QTRY_VERIFY_WITH_TIMEOUT((loaded = TerrainElevation::instance()->heightsIfLoaded({coord})).has_value(), TestTimeout::mediumMs());
        QVERIFY(loaded->ok() && loaded->heights.first() > 10000);
    }
    vehicle()->doSetHome(coord);
    GPSTest::deliverQueuedCalls();
    if (outsideCoverage) {
        verifyExpectedLogMessage();
    }
    QVERIFY(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME));
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 0);
}

void SetHomeTest::_independentHomeUpdates()
{
    _connectMockLink();
    QVERIFY(vehicle());
    auto* const vehicles = MultiVehicleManager::instance();
    expectAppMessage(QRegularExpression(QStringLiteral("Connected to Vehicle [0-9]+")));
    const QPointer<MockLink> secondLink = MockLink::startPX4MockLink();
    QVERIFY(secondLink);
    const auto secondId = secondLink->vehicleId();
    const auto disconnectSecond = qScopeGuard([secondLink, secondId, vehicles] {
        if (secondLink) {
            secondLink->disconnect();
        }
        (void) QTest::qWaitFor([vehicles, secondId] { return !vehicles->getVehicleById(secondId); }, TestTimeout::mediumMs());
    });
    QTRY_VERIFY_WITH_TIMEOUT(vehicles->getVehicleById(secondId), TestTimeout::longMs());
    verifyExpectedLogMessage();
    Vehicle* const second = vehicles->getVehicleById(secondId);
    QVERIFY(second && second != vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(second->isInitialConnectComplete() && second->coordinate().isValid() && vehicle()->coordinate().isValid(), TestTimeout::longMs());

    TestFixtures::SettingsFixture settings;
    settings.setFactValue(SettingsManager::instance()->flyViewSettings()->updateHomePosition(), true);
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*GPSManager::instance()->positionManager(), source);
    QGeoCoordinate firstHome(47, 8, 100);
    QGeoCoordinate secondHome(47, 8, 300);
    vehicle()->_setHomePosition(firstHome);
    second->_setHomePosition(secondHome);
    QGeoPositionInfo fix(QGeoCoordinate(47.1, 8.1), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    {
        const QSignalBlocker firstBlock(mockLink());
        const QSignalBlocker secondBlock(secondLink);
        source.publish(fix);
    }
    QVERIFY(vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME));
    QVERIFY(second->isMavCommandPending(second->defaultComponentId(), MAV_CMD_DO_SET_HOME));
    fix.setCoordinate(QGeoCoordinate(47.2, 8.2));
    source.publish(fix);
    QSignalSpy firstSent(vehicle(), &Vehicle::messagesSentChanged);
    QSignalSpy secondSent(second, &Vehicle::messagesSentChanged);
    secondLink->sendUnexpectedCommandAck(MAV_CMD_DO_SET_HOME, MAV_RESULT_ACCEPTED);
    QVERIFY(firstSent.isEmpty());
    QCOMPARE(secondSent.size(), 1);
    mockLink()->sendUnexpectedCommandAck(MAV_CMD_DO_SET_HOME, MAV_RESULT_ACCEPTED);
    QCOMPARE(firstSent.size(), 1);
    QCOMPARE(secondSent.size(), 1);
    _verifySetHomeCommandInt(mockLink(), fix.coordinate(), firstHome.altitude());
    _verifySetHomeCommandInt(secondLink, fix.coordinate(), secondHome.altitude());
}

void SetHomeTest::_gcsPositionUpdate_data()
{
    QTest::addColumn<bool>("commandInt");
    QTest::addColumn<GPSAltitudeDatum>("datum");
    QTest::addColumn<double>("gcsAltitude");
    QTest::addColumn<double>("verticalAccuracy");
    QTest::addColumn<bool>("hasHome");
    QTest::addColumn<double>("expectedAltitude");
    using Datum = GPSAltitudeDatum;
    for (const bool commandInt : {true, false}) {
        const char* format = commandInt ? "int" : "long";
        QTest::addRow("%s-msl", format) << commandInt << Datum::MeanSeaLevel << 525.0 << 1.0 << true << 525.0;
        QTest::addRow("%s-below-sea-level-without-home", format) << commandInt << Datum::MeanSeaLevel << -17.5 << 1.0 << false << -17.5;
        QTest::addRow("%s-ellipsoid", format) << commandInt << Datum::Ellipsoid << 525.0 << 1.0 << true << 500.0;
        QTest::addRow("%s-unknown-datum", format) << commandInt << Datum::Unknown << 525.0 << 1.0 << true << 500.0;
        QTest::addRow("%s-inaccurate", format) << commandInt << Datum::MeanSeaLevel << 525.0 << 11.0 << true << 500.0;
        QTest::addRow("%s-horizontal-only", format) << commandInt << Datum::MeanSeaLevel << qQNaN() << qQNaN() << true << 500.0;
        QTest::addRow("%s-ellipsoid-without-home", format) << commandInt << Datum::Ellipsoid << 525.0 << 1.0 << false << qQNaN();
        QTest::addRow("%s-no-altitude-or-home", format) << commandInt << Datum::MeanSeaLevel << qQNaN() << qQNaN() << false << qQNaN();
    }
}

void SetHomeTest::_gcsPositionUpdate()
{
    QFETCH(bool, commandInt);
    QFETCH(GPSAltitudeDatum, datum);
    QFETCH(double, gcsAltitude);
    QFETCH(double, verticalAccuracy);
    QFETCH(bool, hasHome);
    QFETCH(double, expectedAltitude);
    if (commandInt) {
        _connectMockLink();
    } else {
        // Skip capability negotiation so the vehicle does not advertise COMMAND_INT.
        _connectMockLinkNoInitialConnectSequence();
    }
    QVERIFY(vehicle());
    QCOMPARE(bool(vehicle()->capabilityBits() & MAV_PROTOCOL_CAPABILITY_COMMAND_INT), commandInt);
    QVERIFY_TRUE_WAIT(vehicle()->coordinate().isValid(), TestTimeout::mediumMs());

    TestFixtures::SettingsFixture settings;
    settings.setFactValue(SettingsManager::instance()->flyViewSettings()->updateHomePosition(), true);
    auto* const positioning = GPSManager::instance()->positionManager();
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*positioning, source, datum);

    QGeoCoordinate home = hasHome ? QGeoCoordinate(47, 8, 500) : QGeoCoordinate();
    vehicle()->_setHomePosition(home);
    const QGeoCoordinate gcsCoord(47.3977419, 8.5455938, gcsAltitude);
    QGeoPositionInfo fix(gcsCoord, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    if (qIsFinite(verticalAccuracy)) {
        fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, verticalAccuracy);
    }
    mockLink()->clearReceivedMavCommandCounts();
    QSignalSpy sent(vehicle(), &Vehicle::messagesSentChanged);
    source.publish(fix);
    QVERIFY(positioning->gcsPosition().isValid());
    if (qIsNaN(expectedAltitude)) {
        QVERIFY(sent.isEmpty());
        // The stationary GCS has no new coordinate to trigger the update when the first home arrives.
        home = QGeoCoordinate(47, 8, 500);
        vehicle()->_setHomePosition(home);
        QCOMPARE(sent.size(), 1);
        expectedAltitude = home.altitude();
    }
    if (commandInt) {
        _verifySetHomeCommandInt(gcsCoord, expectedAltitude);
    } else {
        _verifySetHomeCommandLong(gcsCoord, expectedAltitude);
    }
}

void SetHomeTest::_gcsFixBeforeVehicle_data()
{
    QTest::addColumn<double>("gcsAltitude");
    QTest::addColumn<bool>("versionLost");
    QTest::newRow("home-altitude") << qQNaN() << false;
    QTest::newRow("msl") << 525.0 << false;
    QTest::newRow("home-before-version-timeout") << qQNaN() << true;
}

void SetHomeTest::_gcsFixBeforeVehicle()
{
    QFETCH(double, gcsAltitude);
    QFETCH(bool, versionLost);
    TestFixtures::SettingsFixture settings;
    settings.setFactValue(SettingsManager::instance()->flyViewSettings()->updateHomePosition(), true);
    auto* const positioning = GPSManager::instance()->positionManager();
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*positioning, source, GPSAltitudeDatum::MeanSeaLevel);
    QGeoPositionInfo fix(QGeoCoordinate(47.3977419, 8.5455938, gcsAltitude), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    if (qIsFinite(gcsAltitude)) {
        fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, 1);
    }
    source.publish(fix);

    // Withhold the version so position and home arrive before PX4's assumed capabilities.
    if (versionLost) {
        expectLogMessage("Utilities.StateMachine.RetryableRequestMessageState", QtWarningMsg, QRegularExpression("Max retries exhausted"));
        expectAppMessage(QRegularExpression("Unable to determine the firmware version"));
    }
    _connectMockLink(MAV_AUTOPILOT_PX4, versionLost ? MockConfiguration::FailInitialConnectRequestMessageAutopilotVersionLost : MockConfiguration::FailNone);
    QVERIFY(vehicle());
    if (versionLost) {
        verifyExpectedLogMessage();  // retries exhausted
        verifyExpectedLogMessage();  // unknown firmware version
    }
    QVERIFY(vehicle()->capabilitiesKnown());
    QVERIFY(vehicle()->capabilityBits() & MAV_PROTOCOL_CAPABILITY_COMMAND_INT);
    QVERIFY_TRUE_WAIT(qIsFinite(vehicle()->homePosition().altitude()), TestTimeout::mediumMs());
    _verifySetHomeCommandInt(fix.coordinate(), qIsFinite(gcsAltitude) ? gcsAltitude : vehicle()->homePosition().altitude());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 1);
}

void SetHomeTest::_earlyHomeCommand_data()
{
    QTest::addColumn<int>("result");
    QTest::addColumn<bool>("homeBeforeAck");
    QTest::addColumn<bool>("expectUpdate");
    QTest::newRow("failed-before-origin") << int(MAV_RESULT_FAILED) << false << true;
    QTest::newRow("home-and-new-fix-before-rejection") << int(MAV_RESULT_TEMPORARILY_REJECTED) << true << true;
    QTest::newRow("accepted") << int(MAV_RESULT_ACCEPTED) << false << false;
    QTest::newRow("home-and-new-fix-before-acceptance") << int(MAV_RESULT_ACCEPTED) << true << true;
    QTest::newRow("denied") << int(MAV_RESULT_DENIED) << false << false;
    QTest::newRow("new-fix-before-denial") << int(MAV_RESULT_DENIED) << true << false;
}

void SetHomeTest::_earlyHomeCommand()
{
    QFETCH(int, result);
    QFETCH(bool, homeBeforeAck);
    QFETCH(bool, expectUpdate);
    _connectMockLink();
    QVERIFY(vehicle());
    QVERIFY_TRUE_WAIT(vehicle()->coordinate().isValid(), TestTimeout::mediumMs());
    TestFixtures::SettingsFixture settings;
    settings.setFactValue(SettingsManager::instance()->flyViewSettings()->updateHomePosition(), true);
    auto* const positioning = GPSManager::instance()->positionManager();
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*positioning, source, GPSAltitudeDatum::MeanSeaLevel);
    QGeoCoordinate noHome;
    vehicle()->_setHomePosition(noHome);
    QGeoPositionInfo fix(QGeoCoordinate(47.1, 8.1, 525), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, 1);
    {
        // Suppress MockLink's automatic response so the ACK and home can arrive in either order.
        const QSignalBlocker block(mockLink());
        source.publish(fix);
    }
    QVERIFY(vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME));
    QSignalSpy sent(vehicle(), &Vehicle::messagesSentChanged);
    QGeoCoordinate home(47, 8, 500);
    if (homeBeforeAck) {
        vehicle()->_setHomePosition(home);
        // A second fix must not queue a duplicate or lose the latest position for a retry.
        QSignalSpy results(vehicle(), &Vehicle::mavCommandResult);
        fix.setCoordinate(QGeoCoordinate(47.2, 8.2, 530));
        source.publish(fix);
        QCOMPARE(positioning->gcsPosition(), fix.coordinate());
        QVERIFY(results.isEmpty());
    }
    QVERIFY(sent.isEmpty());
    mockLink()->sendUnexpectedCommandAck(MAV_CMD_DO_SET_HOME, static_cast<MAV_RESULT>(result));
    if (!homeBeforeAck) {
        QVERIFY(sent.isEmpty());
        vehicle()->_setHomePosition(home);
    }
    QCOMPARE(sent.size(), expectUpdate ? 1 : 0);
    if (expectUpdate) {
        _verifySetHomeCommandInt(fix.coordinate(), fix.coordinate().altitude());
        QVERIFY_TRUE_WAIT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME), TestTimeout::mediumMs());
    }
    sent.clear();
    home.setAltitude(501);
    vehicle()->_setHomePosition(home);
    QVERIFY(sent.isEmpty());
    if (homeBeforeAck) {
        mockLink()->clearReceivedMavCommandCounts();
        fix.setCoordinate(QGeoCoordinate(47.3, 8.3, 535));
        source.publish(fix);
        _verifySetHomeCommandInt(fix.coordinate(), fix.coordinate().altitude());
        QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), 1);
    }
}

void SetHomeTest::_deferredHomeUpdate_data()
{
    QTest::addColumn<bool>("waitingForAck");
    QTest::addColumn<HomeUpdateScenario>("scenario");
    QTest::newRow("ack-latest-fix") << true << HomeUpdateScenario::LatestFix;
    QTest::newRow("ack-back-at-start") << true << HomeUpdateScenario::ReturnToStart;
    for (const bool waitingForAck : {true, false}) {
        const char* event = waitingForAck ? "ack" : "home";
        QTest::addRow("%s-expired", event) << waitingForAck << HomeUpdateScenario::Expire;
        QTest::addRow("%s-disabled-then-enabled", event) << waitingForAck << HomeUpdateScenario::Disable;
        QTest::addRow("%s-manual-home", event) << waitingForAck << HomeUpdateScenario::ManualHome;
    }
}

void SetHomeTest::_deferredHomeUpdate()
{
    QFETCH(bool, waitingForAck);
    QFETCH(HomeUpdateScenario, scenario);
    _connectMockLink();
    QVERIFY(vehicle());
    QVERIFY_TRUE_WAIT(vehicle()->coordinate().isValid(), TestTimeout::mediumMs());
    TestFixtures::SettingsFixture settings;
    Fact* const enabled = SettingsManager::instance()->flyViewSettings()->updateHomePosition();
    settings.setFactValue(enabled, true);
    ManualScheduler clock;
    GPSSourceHealth receiver(nullptr, &clock);
    auto* const positioning = GPSManager::instance()->positionManager();
    const GPSTest::ScopedPositionSource binding(*positioning, receiver);
    QGeoCoordinate home = waitingForAck ? QGeoCoordinate(47, 8, 500) : QGeoCoordinate();
    vehicle()->_setHomePosition(home);
    GPSObservation fix;
    const auto publish = [&](double latitude) {
        fix.monotonicTimestampUs = clock.nowUs();
        fix.position = QGeoPositionInfo(QGeoCoordinate(latitude, 8.1), QDateTime::currentDateTimeUtc());
        fix.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
        receiver.updateObservation(fix);
    };
    {
        const QSignalBlocker block(mockLink());
        publish(47.1);
    }
    QVERIFY(positioning->acceptedObservation());
    QCOMPARE(vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME), waitingForAck);
    QSignalSpy sent(vehicle(), &Vehicle::messagesSentChanged);
    QSignalSpy results(vehicle(), &Vehicle::mavCommandResult);
    if (waitingForAck) {
        publish(47.2);
        publish(scenario == HomeUpdateScenario::ReturnToStart ? 47.1 : 47.3);
    }
    QVERIFY(sent.isEmpty());
    QVERIFY(results.isEmpty());

    const auto manualHome = UnitTestTerrainData::flat10Region.center();
    if (scenario == HomeUpdateScenario::Expire) {
        QVERIFY(clock.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT));
    } else if (scenario == HomeUpdateScenario::Disable) {
        enabled->setRawValue(false);
        enabled->setRawValue(true);
    } else if (scenario == HomeUpdateScenario::ManualHome) {
        vehicle()->doSetHome(manualHome);
        if (!waitingForAck) {
            home = QGeoCoordinate(47, 8, 500);
            vehicle()->_setHomePosition(home);
            publish(47.2);
            QVERIFY(sent.isEmpty());
        }
    }
    if (waitingForAck) {
        mockLink()->sendUnexpectedCommandAck(MAV_CMD_DO_SET_HOME, MAV_RESULT_ACCEPTED);
    }
    if (scenario == HomeUpdateScenario::LatestFix) {
        QCOMPARE(sent.size(), 1);
        _verifySetHomeCommandInt(fix.position.coordinate(), home.altitude());
    } else if (scenario == HomeUpdateScenario::ManualHome) {
        _verifySetHomeCommandInt(manualHome, UnitTestTerrainData::Flat10Region::amslElevation);
    } else {
        QVERIFY(sent.isEmpty());
    }
    QVERIFY_TRUE_WAIT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_SET_HOME), TestTimeout::mediumMs());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_HOME), scenario == HomeUpdateScenario::LatestFix || scenario == HomeUpdateScenario::ManualHome ? 1 : 0);
    sent.clear();
    home = QGeoCoordinate(47, 8, 501);
    vehicle()->_setHomePosition(home);
    QVERIFY(sent.isEmpty());
}

UT_REGISTER_TEST(SetHomeTest, TestLabel::Integration, TestLabel::Vehicle)
