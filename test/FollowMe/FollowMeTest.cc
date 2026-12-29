#include "FollowMeTest.h"

#include <cmath>

#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QtMath>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "FollowMe.h"
#include "GPSManager.h"
#include "GeoidHeight.h"
#include "MAVLinkLib.h"
#include "ManualScheduler.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "PositionManager.h"
#include "SettingsManager.h"
#include "Support/GPSTestHelpers.h"
#include "Vehicle.h"

void FollowMeTest::_testFollowMe()
{
    // MockLink has no configured follow mode.
    ignoreLogMessage("FirmwarePlugin.PX4FirmwarePlugin", QtWarningMsg, QRegularExpression("Unknown flight Mode"));
    ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("setFlightMode failed"));
    FollowMe::instance()->init();
    // Unit tests otherwise have no position for this device.
    auto* positioning = GPSManager::instance()->positionManager();
    GPSTest::PositionSource gcsSource;
    const GPSTest::ScopedPositionSource binding(*positioning, gcsSource, GPSAltitudeDatum::MeanSeaLevel);
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    MultiVehicleManager* vehicleMgr = MultiVehicleManager::instance();
    Vehicle* vehicle = vehicleMgr->activeVehicle();
    QVERIFY(vehicle);
    vehicle->setFlightMode(vehicle->followFlightMode());
    SettingsManager::instance()->appSettings()->followTarget()->setRawValue(1);
    QGeoPositionInfo fix(QGeoCoordinate(47.3977420, 8.5455941, 488.), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1.0);
    fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, 1.0);
    QSignalSpy spyGCSMotionReport(vehicle, &Vehicle::messagesSentChanged);
    gcsSource.publish(fix);
    QVERIFY(!spyGCSMotionReport.isEmpty());
    _disconnectMockLink();
}

void FollowMeTest::_reportsEachFixOnce()
{
    using namespace std::chrono_literals;
    FollowMe::instance()->init();
    Fact* const followTarget = SettingsManager::instance()->appSettings()->followTarget();
    followTarget->setRawValue(0);
    QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    QVERIFY(vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->homePosition().isValid() && qIsFinite(vehicle()->homePosition().altitude()), TestTimeout::mediumMs());
    followTarget->setRawValue(1);

    ManualScheduler scheduler;
    GPSSourceHealth health(nullptr, &scheduler);
    const GPSTest::ScopedPositionSource binding(*GPSManager::instance()->positionManager(), health);
    GPSObservation observation;
    observation.position = QGeoPositionInfo(QGeoCoordinate(47, 8), QDateTime::currentDateTimeUtc());
    observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    const auto sentFor = [&](std::chrono::milliseconds elapsed) {
        (void) scheduler.advanceBy(elapsed);
        observation.monotonicTimestampUs = scheduler.nowUs();
        QSignalSpy sent(vehicle(), &Vehicle::messagesSentChanged);
        health.updateObservation(observation);
        return sent.size();
    };
    QCOMPARE(sentFor(1s), 1);
    // The same fix again.
    QCOMPARE(sentFor(0ms), 0);
    // A new fix counts even if the position did not change.
    QCOMPARE(sentFor(1s), 1);
    QCOMPARE(sentFor(100ms), 0);
    QCOMPARE(sentFor(100ms), 1);
    followTarget->setRawValue(0);
    QCOMPARE(sentFor(1s), 0);
}

void FollowMeTest::_motionPolicyReports_data()
{
    using Datum = GPSAltitudeDatum;
    QTest::addColumn<double>("speed");
    QTest::addColumn<bool>("hasCourse");
    QTest::addColumn<double>("verticalAccuracy");
    QTest::addColumn<double>("altitude");
    QTest::addColumn<bool>("hasHorizontalAccuracy");
    QTest::addColumn<bool>("hasPreviousReport");
    QTest::addColumn<bool>("ardupilot");
    QTest::addColumn<Datum>("datum");
    QTest::addColumn<double>("antennaHeading");
    QTest::newRow("moving") << 2.0 << true << 1.0 << 500.0 << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("below-sea-level") << 2.0 << true << 1.0 << -17.5 << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("moving-after-previous-report") << 2.0 << true << 1.0 << 500.0 << true << true << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("slow") << 0.1 << true << 1.0 << 500.0 << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("no-course") << 2.0 << false << 1.0 << 500.0 << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("no-motion-or-vertical-attributes") << qQNaN() << false << qQNaN() << 500.0 << true << false << false << Datum::Unknown << qQNaN();
    QTest::newRow("uncertain-altitude") << 2.0 << true << 11.0 << 500.0 << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("uncertain-altitude-after-report") << 2.0 << true << 11.0 << 500.0 << true << true << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("missing-vertical-accuracy-after-report") << 2.0 << true << qQNaN() << 500.0 << true << true << false << Datum::Unknown << qQNaN();
    QTest::newRow("missing-altitude") << 2.0 << true << 1.0 << qQNaN() << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("missing-altitude-after-report") << 2.0 << true << 1.0 << qQNaN() << true << true << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("infinite-altitude") << 2.0 << true << 1.0 << qInf() << true << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("ellipsoid-after-msl") << 2.0 << true << 1.0 << 500.0 << true << true << false << Datum::Ellipsoid << qQNaN();
    QTest::newRow("unknown-datum") << 2.0 << true << 1.0 << 500.0 << true << false << false << Datum::Unknown << qQNaN();
    QTest::newRow("no-horizontal-accuracy") << 2.0 << true << 1.0 << 500.0 << false << false << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("ardupilot-home-altitude") << 2.0 << true << 1.0 << 500.0 << true << false << true << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("ardupilot-stopped") << 0.1 << true << 1.0 << 500.0 << true << false << true << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("ardupilot-stopped-after-report") << 0.1 << true << 1.0 << 500.0 << true << true << true << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("ardupilot-2d-after-report") << 2.0 << true << qQNaN() << qQNaN() << true << true << true << Datum::Unknown << qQNaN();
    QTest::newRow("antenna-heading") << 2.0 << true << 1.0 << 500.0 << true << false << false << Datum::MeanSeaLevel << 45.0;
    QTest::newRow("antenna-heading-stopped") << 0.1 << true << 1.0 << 500.0 << true << false << false << Datum::MeanSeaLevel << 315.0;
    QTest::newRow("stopped-after-report") << 0.1 << true << 1.0 << 500.0 << true << true << false << Datum::MeanSeaLevel << qQNaN();
    QTest::newRow("ardupilot-antenna-heading-stopped-after-report") << 0.1 << true << 1.0 << 500.0 << true << true << true << Datum::MeanSeaLevel << 45.0;
}

void FollowMeTest::_motionPolicyReports()
{
    QFETCH(double, speed);
    QFETCH(bool, hasCourse);
    QFETCH(double, verticalAccuracy);
    QFETCH(double, altitude);
    QFETCH(bool, hasHorizontalAccuracy);
    QFETCH(bool, hasPreviousReport);
    QFETCH(bool, ardupilot);
    QFETCH(GPSAltitudeDatum, datum);
    QFETCH(double, antennaHeading);
    if (ardupilot && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    SettingsManager::instance()->appSettings()->followTarget()->setRawValue(0);
    if (ardupilot) {
        QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_ARDUPILOTMEGA));
    } else {
        QVERIFY_NO_FAILURE(_connectMockLinkNoInitialConnectSequence());
    }
    QVERIFY(vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->homePosition().isValid() && qIsFinite(vehicle()->homePosition().altitude()), TestTimeout::mediumMs());
    const uint32_t messageId = ardupilot ? MAVLINK_MSG_ID_GLOBAL_POSITION_INT : MAVLINK_MSG_ID_FOLLOW_TARGET;
    auto* positioning = GPSManager::instance()->positionManager();
    ManualScheduler scheduler;
    GPSSourceHealth health(nullptr, &scheduler);
    const GPSTest::ScopedPositionSource binding(*positioning, health, 7);
    GPSObservation observation;
    observation.sessionId = 7;
    observation.altitudeDatum = datum;
    observation.monotonicTimestampUs = scheduler.nowUs();
    observation.position = QGeoPositionInfo(QGeoCoordinate(47, 8, altitude), QDateTime::currentDateTimeUtc());
    if (hasHorizontalAccuracy) {
        observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    }
    if (qIsFinite(verticalAccuracy)) {
        observation.position.setAttribute(QGeoPositionInfo::VerticalAccuracy, verticalAccuracy);
    }
    if (hasCourse) {
        observation.position.setAttribute(QGeoPositionInfo::Direction, 90);
    }
    if (qIsFinite(speed)) {
        observation.position.setAttribute(QGeoPositionInfo::GroundSpeed, speed);
    }
    observation.velocityDownMetersPerSecond = -0.5;
    if (qIsFinite(antennaHeading)) {
        observation.antennaHeadingDegrees = antennaHeading;
    }
    FollowMe follow;
    QVERIFY(QMetaObject::invokeMethod(&follow, "_settingsChanged", Qt::DirectConnection, Q_ARG(QVariant, QVariant(1))));
    if (hasPreviousReport) {
        auto previousObservation = observation;
        previousObservation.altitudeDatum = GPSAltitudeDatum::MeanSeaLevel;
        previousObservation.position.setCoordinate(QGeoCoordinate(46, 7, 400));
        previousObservation.position.setAttribute(QGeoPositionInfo::Direction, 270);
        previousObservation.position.setAttribute(QGeoPositionInfo::GroundSpeed, 2);
        health.updateObservation(previousObservation);
        QVERIFY(QMetaObject::invokeMethod(&follow, "_sendGCSMotionReport", Qt::DirectConnection));
        QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(messageId), 1, TestTimeout::mediumMs());
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
        observation.monotonicTimestampUs = scheduler.nowUs();
    }
    health.updateObservation(observation);
    const int previousReportCount = mockLink()->receivedMavlinkMessageCount(messageId);
    QSignalSpy sent(vehicle(), &Vehicle::messagesSentChanged);
    QVERIFY(QMetaObject::invokeMethod(&follow, "_sendGCSMotionReport", Qt::DirectConnection));
    const bool expectedReport = hasHorizontalAccuracy;
    QCOMPARE(sent.size(), expectedReport ? 1 : 0);
    if (!expectedReport) {
        return;
    }
    QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(messageId), previousReportCount + 1, TestTimeout::mediumMs());
    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(messageId, message));
    const bool reliableCourse = hasCourse && speed >= 0.5;
    const bool hasAntennaHeading = qIsFinite(antennaHeading);
    const double expectedHeading = hasAntennaHeading ? antennaHeading : reliableCourse ? 90.0 : hasPreviousReport ? 270.0 : qQNaN();
    if (ardupilot) {
        mavlink_global_position_int_t report{};
        mavlink_msg_global_position_int_decode(&message, &report);
        QCOMPARE(report.lat, 470000000);
        QCOMPARE(report.lon, 80000000);
        QCOMPARE(report.alt, static_cast<int32_t>(vehicle()->homePosition().altitude() * 1000));
        // Its altitude is the home altitude, which does not climb with the ground station.
        QCOMPARE(report.vz, int16_t(0));
        QCOMPARE(report.hdg, qIsFinite(expectedHeading) ? static_cast<uint16_t>(expectedHeading * 100) : UINT16_MAX);
    } else {
        mavlink_follow_target_t report{};
        mavlink_msg_follow_target_decode(&message, &report);
        QCOMPARE(report.lat, 470000000);
        QCOMPARE(report.lon, 80000000);
        uint8_t capabilities = FOLLOW_TARGET_CAP_FLAGS_POS;
        if (reliableCourse) {
            capabilities |= FOLLOW_TARGET_CAP_FLAGS_VEL;
        }
        if (qIsFinite(expectedHeading)) {
            capabilities |= FOLLOW_TARGET_CAP_FLAGS_ATT_RATES;
            const double halfYaw = qDegreesToRadians(expectedHeading) / 2;
            QCOMPARE(report.attitude_q[0], static_cast<float>(std::cos(halfYaw)));
            QCOMPARE(report.attitude_q[3], static_cast<float>(std::sin(halfYaw)));
        } else {
            QCOMPARE(report.attitude_q[0], 0.0f);
            QCOMPARE(report.attitude_q[3], 0.0f);
        }
        QCOMPARE(report.est_capabilities, capabilities);
        QCOMPARE(report.attitude_q[1], 0.0f);
        QCOMPARE(report.attitude_q[2], 0.0f);
        QVERIFY(qAbs(report.vel[0]) < 0.0001);
        QCOMPARE(report.vel[1], reliableCourse ? float(speed) : 0.0f);
        const bool hasMsl = datum != GPSAltitudeDatum::Unknown && qIsFinite(altitude);
        const double altitudeMsl = datum == GPSAltitudeDatum::Ellipsoid ? altitude - geoidHeight(QGeoCoordinate(47, 8)).value_or(qQNaN()) : altitude;
        QCOMPARE(report.vel[2], hasMsl && reliableCourse ? -0.5f : 0.0f);
        QCOMPARE(report.position_cov[2], hasMsl && qIsFinite(verticalAccuracy) ? float(verticalAccuracy) : 0.0f);
        QCOMPARE(report.alt, float(hasMsl ? altitudeMsl : vehicle()->homePosition().altitude()));
        if (!hasMsl) {
            QGeoCoordinate noHome;
            vehicle()->_setHomePosition(noHome);
            sent.clear();
            QVERIFY(QMetaObject::invokeMethod(&follow, "_sendGCSMotionReport", Qt::DirectConnection));
            QVERIFY(sent.isEmpty());
        }
    }
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(5)));
    sent.clear();
    QVERIFY(QMetaObject::invokeMethod(&follow, "_sendGCSMotionReport", Qt::DirectConnection));
    QVERIFY(sent.isEmpty());
}

void FollowMeTest::_fallbackAltitudePerVehicle()
{
    SettingsManager::instance()->appSettings()->followTarget()->setRawValue(0);
    QVERIFY_NO_FAILURE(_connectMockLink());
    QVERIFY(vehicle());
    const auto [second, secondLink] = connectAdditionalVehicle([] { return MockLink::startPX4MockLink(); });
    QVERIFY(second);

    auto* const positioning = GPSManager::instance()->positionManager();
    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*positioning, source, GPSAltitudeDatum::Unknown);
    QGeoPositionInfo fix(QGeoCoordinate(47, 8, 450), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, 2);
    source.publish(fix);

    FollowMe follow;
    QVERIFY(QMetaObject::invokeMethod(&follow, "_settingsChanged", Qt::DirectConnection, Q_ARG(QVariant, QVariant(1))));
    QGeoCoordinate firstHome(47, 8, 100);
    QGeoCoordinate secondHome(47, 8, 300);
    vehicle()->_setHomePosition(firstHome);
    second->_setHomePosition(secondHome);
    QVERIFY(QMetaObject::invokeMethod(&follow, "_sendGCSMotionReport", Qt::DirectConnection));
    const auto verifyAltitude = [](MockLink* link, float expected) {
        mavlink_message_t message{};
        QTRY_VERIFY_WITH_TIMEOUT(link->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_FOLLOW_TARGET, message), TestTimeout::mediumMs());
        mavlink_follow_target_t report{};
        mavlink_msg_follow_target_decode(&message, &report);
        QCOMPARE(report.alt, expected);
        QCOMPARE(report.position_cov[2], 0.0f);
    };
    verifyAltitude(mockLink(), 100.0f);
    verifyAltitude(secondLink, 300.0f);

    // A missing home suppresses only that vehicle's target.
    QGeoCoordinate noHome;
    vehicle()->_setHomePosition(noHome);
    QSignalSpy firstSent(vehicle(), &Vehicle::messagesSentChanged);
    QSignalSpy secondSent(second, &Vehicle::messagesSentChanged);
    QVERIFY(QMetaObject::invokeMethod(&follow, "_sendGCSMotionReport", Qt::DirectConnection));
    QVERIFY(firstSent.isEmpty());
    QCOMPARE(secondSent.size(), 1);
}

void FollowMeTest::_enabledWithVehicleConnected()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    Fact* const followTarget = SettingsManager::instance()->appSettings()->followTarget();
    FollowMe::instance()->init();
    followTarget->setRawValue(0);
    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_ARDUPILOTMEGA));
    QVERIFY(vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->homePosition().isValid(), TestTimeout::mediumMs());
    followTarget->setRawValue(2);

    GPSTest::PositionSource source;
    const GPSTest::ScopedPositionSource binding(*GPSManager::instance()->positionManager(), source, GPSAltitudeDatum::MeanSeaLevel);
    QGeoPositionInfo fix(QGeoCoordinate(47, 8, 450), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    source.publish(fix);
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GLOBAL_POSITION_INT), 0);

    vehicle()->setFlightMode(vehicle()->followFlightMode());
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), vehicle()->followFlightMode(), TestTimeout::mediumMs());
    source.publish(fix);
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GLOBAL_POSITION_INT) > 0, TestTimeout::shortMs());
}

UT_REGISTER_TEST(FollowMeTest)
