#include "RemoteIDManagerTest.h"

#include <chrono>
#include <optional>

#include "Fact.h"
#include "GPSManager.h"
#include "MAVLinkLib.h"
#include "ManualScheduler.h"
#include "MockLink.h"
#include "PositionManager.h"
#include "RemoteIDManager.h"
#include "RemoteIDSettings.h"
#include "SettingsManager.h"
#include "Support/GPSTestHelpers.h"
#include "Vehicle.h"

using namespace std::chrono_literals;

namespace {

constexpr const char* kValidFullOperatorID = "FIN87astrdge12k8-xyz";
constexpr const char* kValidPublicOperatorID = "FIN87astrdge12k8";

using GPSTest::PositionSource;
using GPSTest::ScopedPositionSource;

}  // namespace

void RemoteIDManagerTest::init()
{
    VehicleTestNoInitialConnect::init();

    RemoteIDSettings* settings = SettingsManager::instance()->remoteIDSettings();
    QVERIFY(settings);
    QVERIFY(vehicle());
    QVERIFY(vehicle()->remoteIDManager());

    // Region is restored first: its change handler writes sendOperatorID and locationType
    _savedSettings.emplace();
    for (Fact* const fact :
         {settings->region(), settings->operatorIDType(), settings->operatorIDEU(), settings->operatorIDFAA(), settings->sendOperatorID(), settings->locationType()}) {
        _savedSettings->restoreOnExit(fact);
    }
}

void RemoteIDManagerTest::cleanup()
{
    _savedSettings.reset();
    VehicleTestNoInitialConnect::cleanup();
}

// The basic-ID-missing flag must track the CURRENT arm status error: it is set while the
// RID device reports "missing basic_id message" and cleared when the device moves on to
// failing for a different reason (otherwise the UI keeps blaming basic ID forever)
void RemoteIDManagerTest::_basicIDMissingFlagFollowsArmStatusError()
{
    RemoteIDManager* manager = vehicle()->remoteIDManager();

    mockLink()->setRemoteIDArmStatus(MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC, QStringLiteral("missing basic_id message"));
    QTRY_VERIFY_WITH_TIMEOUT(manager->vehicleReportsBasicIDMissing(), 10000);
    QVERIFY(!manager->armStatusGoodToArm());

    // Different pre-arm failure: basic ID is no longer the reported problem
    mockLink()->setRemoteIDArmStatus(MAV_ODID_ARM_STATUS_PRE_ARM_FAIL_GENERIC, QStringLiteral("operator location invalid"));
    QTRY_VERIFY_WITH_TIMEOUT(!manager->vehicleReportsBasicIDMissing(), 10000);
    QVERIFY(!manager->armStatusGoodToArm());

    // Device recovers: the stale error text must clear so the UI stops showing it
    mockLink()->setRemoteIDArmStatus(MAV_ODID_ARM_STATUS_GOOD_TO_ARM, QString());
    QTRY_VERIFY_WITH_TIMEOUT(manager->armStatusGoodToArm(), 10000);
    QTRY_VERIFY_WITH_TIMEOUT(manager->armStatusError().isEmpty(), 10000);
}

// Operator ID broadcast starts when the ID is valid and stops when it becomes invalid
void RemoteIDManagerTest::_operatorIDBroadcastGating()
{
    RemoteIDSettings* settings = SettingsManager::instance()->remoteIDSettings();

    settings->region()->setRawValue(static_cast<int>(RemoteIDSettings::RegionOperation::EU));
    settings->operatorIDType()->setRawValue(0);
    settings->operatorIDEU()->setRawValue(QString::fromLatin1(kValidFullOperatorID));

    // MockLink sends GOOD_TO_ARM at 1Hz which brings comms up and starts the send loop
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_OPEN_DRONE_ID_OPERATOR_ID) >= 1, 10000);

    settings->operatorIDEU()->setRawValue(QString());
    QVERIFY(!SettingsManager::instance()->remoteIDSettings()->operatorIDValidForRegion());

    // Send once to drain any in-flight send, then verify OPERATOR_ID stops while SYSTEM (always sent) goes on
    const auto sendAndWaitForSystem = [this] {
        const int systemCount = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM);
        QVERIFY(QMetaObject::invokeMethod(vehicle()->remoteIDManager(), "_sendMessages", Qt::DirectConnection));
        QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM) >= systemCount + 1, 5000);
    };
    QVERIFY_NO_FAILURE(sendAndWaitForSystem());

    const int operatorIDCount = mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_OPEN_DRONE_ID_OPERATOR_ID);
    QVERIFY_NO_FAILURE(sendAndWaitForSystem());
    QCOMPARE(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_OPEN_DRONE_ID_OPERATOR_ID), operatorIDCount);
}

// The 20-byte operator_id field must be null-padded past the 16-char public ID
void RemoteIDManagerTest::_operatorIDBroadcastNullPadded()
{
    RemoteIDSettings* settings = SettingsManager::instance()->remoteIDSettings();

    settings->region()->setRawValue(static_cast<int>(RemoteIDSettings::RegionOperation::EU));
    settings->operatorIDType()->setRawValue(0);
    settings->operatorIDEU()->setRawValue(QString::fromLatin1(kValidFullOperatorID));

    // Send directly; _operatorIDBroadcastGating covers the periodic send loop
    QVERIFY(QMetaObject::invokeMethod(vehicle()->remoteIDManager(), "_sendMessages", Qt::DirectConnection));
    QTRY_VERIFY_WITH_TIMEOUT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_OPEN_DRONE_ID_OPERATOR_ID) >= 1, 10000);

    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_OPEN_DRONE_ID_OPERATOR_ID, message));

    mavlink_open_drone_id_operator_id_t operatorIdMsg{};
    mavlink_msg_open_drone_id_operator_id_decode(&message, &operatorIdMsg);

    const QByteArray expectedPublicID = QByteArray(kValidPublicOperatorID);
    QCOMPARE(QByteArray(operatorIdMsg.operator_id, expectedPublicID.size()), expectedPublicID);
    for (size_t i = expectedPublicID.size(); i < sizeof(operatorIdMsg.operator_id); i++) {
        QCOMPARE(operatorIdMsg.operator_id[i], '\0');
    }
}

void RemoteIDManagerTest::_liveGpsFailureDiagnostics_data()
{
    QTest::addColumn<int>("error");
    QTest::addColumn<PositionManager::SourceStatus>("status");
    QTest::addColumn<QString>("diagnostic");
    QTest::newRow("stale") << int(QGeoPositionInfoSource::NoError) << PositionManager::SourceStatus::Stale << QStringLiteral("Position data is stale");
    QTest::newRow("inaccurate") << int(QGeoPositionInfoSource::NoError) << PositionManager::SourceStatus::InvalidFix
                                << QStringLiteral("Position fix does not meet accuracy requirements");
    QTest::newRow("permission-denied") << int(QGeoPositionInfoSource::AccessError) << PositionManager::SourceStatus::PermissionDenied
                                       << QStringLiteral("Location permission denied");
    QTest::newRow("backend-unavailable") << int(QGeoPositionInfoSource::ClosedError) << PositionManager::SourceStatus::BackendUnavailable
                                         << QStringLiteral("This device's location service is off or unavailable");
}

void RemoteIDManagerTest::_liveGpsFailureDiagnostics()
{
    QFETCH(int, error);
    QFETCH(PositionManager::SourceStatus, status);
    QFETCH(QString, diagnostic);

    auto* settings = SettingsManager::instance()->remoteIDSettings();
    auto* manager = vehicle()->remoteIDManager();
    auto* positioning = GPSManager::instance()->positionManager();
    // A fix goes stale on a receiver source whose clock the test advances; the other failures are this device's.
    const bool stale = status == PositionManager::SourceStatus::Stale;
    PositionSource source;
    ManualScheduler scheduler;
    GPSSourceHealth receiver(nullptr, &scheduler);
    std::optional<ScopedPositionSource> binding;
    if (stale) {
        binding.emplace(*positioning, receiver);
    } else {
        binding.emplace(*positioning, source, GPSAltitudeDatum::Ellipsoid);
    }
    const auto publish = [&](const QGeoPositionInfo& fix) {
        if (!stale) {
            source.publish(fix);
            return;
        }
        GPSObservation observation;
        observation.monotonicTimestampUs = scheduler.nowUs();
        observation.position = fix;
        observation.altitudeDatum = GPSAltitudeDatum::Ellipsoid;
        receiver.updateObservation(observation);
    };
    settings->region()->setRawValue(static_cast<int>(RemoteIDSettings::RegionOperation::EU));
    settings->locationType()->setRawValue(RemoteIDManager::LocationTypes::LiveGNSS);

    QCOMPARE(positioning->sourceStatus(), PositionManager::SourceStatus::WaitingForFix);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QVERIFY(!manager->gcsPositionUsable());
    QCOMPARE(manager->gcsPositionError(), QStringLiteral("Waiting for a position fix"));

    QGeoPositionInfo fix(QGeoCoordinate(47, 8, 500), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, 1);
    publish(fix);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QVERIFY(manager->gcsPositionUsable());
    QCOMPARE(manager->gcsPositionError(), QString());

    mavlink_message_t message{};
    mavlink_open_drone_id_system_t system{};
    QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                                 if (!mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM, message)) {
                                     return false;
                                 }
                                 mavlink_msg_open_drone_id_system_decode(&message, &system);
                                 return system.operator_latitude == 470000000 && system.operator_longitude == 80000000;
                             })(),
                             5000);

    expectLogMessage("Vehicle.RemoteIDManager", QtWarningMsg, QRegularExpression(QRegularExpression::escape(diagnostic)));
    if (error != QGeoPositionInfoSource::NoError) {
        source.fail(static_cast<QGeoPositionInfoSource::Error>(error));
    } else if (stale) {
        QVERIFY(scheduler.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT));
    } else {
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 101);
        publish(fix);
    }
    QTRY_COMPARE_WITH_TIMEOUT(positioning->sourceStatus(), status, 1000);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    verifyExpectedLogMessage();
    QVERIFY(!manager->gcsPositionUsable());
    QCOMPARE(manager->gcsPositionError(), diagnostic);
    QVERIFY(!positioning->acceptedObservation());

    QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                                 if (!mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM, message)) {
                                     return false;
                                 }
                                 mavlink_msg_open_drone_id_system_decode(&message, &system);
                                 return system.operator_latitude == 0 && system.operator_longitude == 0;
                             })(),
                             5000);

    fix.setTimestamp(QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    publish(fix);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QVERIFY(manager->gcsPositionUsable());
    QCOMPARE(positioning->gcsPosition(), fix.coordinate());
}

void RemoteIDManagerTest::_fixedLocationPolicy_data()
{
    QTest::addColumn<bool>("faa");
    QTest::addColumn<double>("latitude");
    QTest::addColumn<double>("longitude");
    QTest::addColumn<QString>("error");
    QTest::addColumn<bool>("sent");
    const QString notForFAA = QStringLiteral("The FAA region requires Live GNSS, not a fixed location");
    const QString notSet = QStringLiteral("The fixed location is not set");
    QTest::newRow("eu") << false << 47. << 8. << QString() << true;
    QTest::newRow("eu-equator") << false << 0. << 8. << QString() << true;
    QTest::newRow("eu-not-set") << false << 0. << 0. << notSet << false;
    // The flag reports the rule, but the position the user entered is still sent.
    QTest::newRow("faa") << true << 47. << 8. << notForFAA << true;
    QTest::newRow("faa-not-set") << true << 0. << 0. << notForFAA << false;
}

void RemoteIDManagerTest::_fixedLocationPolicy()
{
    QFETCH(bool, faa);
    QFETCH(double, latitude);
    QFETCH(double, longitude);
    QFETCH(QString, error);
    QFETCH(bool, sent);
    auto* settings = SettingsManager::instance()->remoteIDSettings();
    auto* manager = vehicle()->remoteIDManager();
    TestFixtures::SettingsFixture saved;
    saved.restoreOnExit(settings->latitudeFixed());
    saved.restoreOnExit(settings->longitudeFixed());
    saved.restoreOnExit(settings->altitudeFixed());
    settings->region()->setRawValue(int(faa ? RemoteIDSettings::RegionOperation::FAA : RemoteIDSettings::RegionOperation::EU));
    settings->locationType()->setRawValue(RemoteIDManager::FIXED);
    settings->latitudeFixed()->setRawValue(latitude);
    settings->longitudeFixed()->setRawValue(longitude);
    settings->altitudeFixed()->setRawValue(500);

    if (!error.isEmpty()) {
        expectLogMessage("Vehicle.RemoteIDManager", QtWarningMsg, QRegularExpression(QRegularExpression::escape(error)));
    }
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    if (!error.isEmpty()) {
        verifyExpectedLogMessage();
    }
    QCOMPARE(manager->gcsPositionUsable(), error.isEmpty());
    QCOMPARE(manager->gcsPositionError(), error);
    QTRY_VERIFY_WITH_TIMEOUT(([&]() {
                                 mavlink_message_t message{};
                                 if (!mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM, message)) {
                                     return false;
                                 }
                                 mavlink_open_drone_id_system_t system{};
                                 mavlink_msg_open_drone_id_system_decode(&message, &system);
                                 return system.operator_latitude == int(latitude * 1e7) && system.operator_longitude == int(longitude * 1e7) &&
                                     system.operator_altitude_geo == (sent ? 500.0f : -1000.0f);
                             })(),
                             TestTimeout::mediumMs());
}

void RemoteIDManagerTest::_gpsAltitudePolicy_data()
{
    QTest::addColumn<bool>("faa");
    QTest::addColumn<double>("altitude");
    QTest::addColumn<double>("verticalAccuracy");
    QTest::addColumn<double>("ellipsoid");
    QTest::addColumn<bool>("usable");
    QTest::addColumn<GPSAltitudeDatum>("datum");
    // How each datum becomes a Remote ID altitude is GPSSourceHealthTest's; these rows cover the region rules.
    // Without an ellipsoid height, the altitude of another datum is sent, with a warning.
    QTest::newRow("msl-without-geoid") << true << 500.0 << 1.0 << qQNaN() << true << GPSAltitudeDatum::MeanSeaLevel;
    QTest::newRow("unknown-datum") << true << 500.0 << 1.0 << qQNaN() << true << GPSAltitudeDatum::Unknown;
    QTest::newRow("msl-with-ellipsoid") << true << 500.0 << 1.0 << 550.0 << true << GPSAltitudeDatum::MeanSeaLevel;
    QTest::newRow("declared-ellipsoid") << true << 500.0 << 1.0 << qQNaN() << true << GPSAltitudeDatum::Ellipsoid;
    // The ground-station position drops an altitude without a usable vertical accuracy; Remote ID still sends it.
    QTest::newRow("poor-vertical-accuracy") << true << 500.0 << 100.0 << qQNaN() << true << GPSAltitudeDatum::Ellipsoid;
    QTest::newRow("no-vertical-accuracy") << true << 500.0 << qQNaN() << qQNaN() << true << GPSAltitudeDatum::Ellipsoid;
    QTest::newRow("ellipsoid-only") << true << qQNaN() << qQNaN() << 550.0 << true << GPSAltitudeDatum::Unknown;
    QTest::newRow("faa-missing-altitude") << true << qQNaN() << qQNaN() << qQNaN() << false << GPSAltitudeDatum::Ellipsoid;
    QTest::newRow("eu-missing-altitude") << false << qQNaN() << qQNaN() << qQNaN() << true << GPSAltitudeDatum::Unknown;
}

void RemoteIDManagerTest::_gpsAltitudePolicy()
{
    QFETCH(bool, faa);
    QFETCH(double, altitude);
    QFETCH(double, verticalAccuracy);
    QFETCH(double, ellipsoid);
    QFETCH(bool, usable);
    QFETCH(GPSAltitudeDatum, datum);
    const bool notGeodetic = datum != GPSAltitudeDatum::Ellipsoid && qIsFinite(altitude) && !qIsFinite(ellipsoid);
    auto* settings = SettingsManager::instance()->remoteIDSettings();
    auto* manager = vehicle()->remoteIDManager();
    auto* positioning = GPSManager::instance()->positionManager();
    ManualScheduler scheduler;
    GPSSourceHealth health(nullptr, &scheduler);
    const ScopedPositionSource binding(*positioning, health, 7);
    settings->region()->setRawValue(int(faa ? RemoteIDSettings::RegionOperation::FAA : RemoteIDSettings::RegionOperation::EU));
    settings->locationType()->setRawValue(RemoteIDManager::LiveGNSS);
    GPSObservation observation;
    observation.sessionId = 7;
    observation.monotonicTimestampUs = scheduler.nowUs();
    observation.position = QGeoPositionInfo(QGeoCoordinate(47, 8, altitude), QDateTime::currentDateTimeUtc());
    observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    observation.altitudeDatum = datum;
    if (qIsFinite(verticalAccuracy)) {
        observation.position.setAttribute(QGeoPositionInfo::VerticalAccuracy, verticalAccuracy);
    }
    if (qIsFinite(ellipsoid)) {
        observation.altitudeEllipsoidMeters = ellipsoid;
    }
    if (notGeodetic) {
        expectLogMessage("Vehicle.RemoteIDManager", QtWarningMsg, QRegularExpression(QStringLiteral("not a WGS84 ellipsoid height")));
    }
    health.updateObservation(observation);
    QVERIFY(positioning->acceptedObservation(GPSObservation::PositionUse::RemoteID));
    if (!(verticalAccuracy <= 10)) {
        QVERIFY(qIsNaN(positioning->gcsPosition().altitude()));
    }
    if (!usable) {
        expectLogMessage("Vehicle.RemoteIDManager", QtWarningMsg, QRegularExpression(QStringLiteral("requires a position with altitude")));
    }
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QCOMPARE(manager->gcsPositionUsable(), usable);
    if (!usable || notGeodetic) {
        verifyExpectedLogMessage();
    }
    // The warning is given once, not on every message.
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    const double acceptedAltitude = qIsFinite(ellipsoid) ? ellipsoid : altitude;
    const float expectedAltitude = usable && qIsFinite(acceptedAltitude) ? float(acceptedAltitude) : -1000.0f;
    QTRY_VERIFY_WITH_TIMEOUT(
        ([&]() {
            mavlink_message_t message{};
            if (!mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_OPEN_DRONE_ID_SYSTEM, message)) {
                return false;
            }
            mavlink_open_drone_id_system_t system{};
            mavlink_msg_open_drone_id_system_decode(&message, &system);
            // clang-format off
            return system.operator_latitude == (usable ? 470000000 : 0) &&
                   system.operator_longitude == (usable ? 80000000 : 0) &&
                   system.operator_altitude_geo == expectedAltitude;
            // clang-format on
        })(),
        TestTimeout::mediumMs());
}

void RemoteIDManagerTest::_liveGpsArrivalBudget_data()
{
    QTest::addColumn<int>("utcJumpSeconds");
    QTest::newRow("steady-utc") << 0;
    QTest::newRow("utc-jumped-forward") << 86400;
    QTest::newRow("utc-jumped-backward") << -86400;
}

void RemoteIDManagerTest::_liveGpsArrivalBudget()
{
    QFETCH(int, utcJumpSeconds);
    auto* settings = SettingsManager::instance()->remoteIDSettings();
    auto* manager = vehicle()->remoteIDManager();
    auto* positioning = GPSManager::instance()->positionManager();
    ManualScheduler scheduler;
    GPSSourceHealth health(nullptr, &scheduler);
    health.setFreshnessTimeout(60000ms);
    const ScopedPositionSource binding(*positioning, health);
    settings->region()->setRawValue(int(RemoteIDSettings::RegionOperation::FAA));
    settings->locationType()->setRawValue(RemoteIDManager::LiveGNSS);
    GPSObservation observation;
    observation.monotonicTimestampUs = scheduler.nowUs();
    observation.position = QGeoPositionInfo(QGeoCoordinate(47, 8, 500), QDateTime::currentDateTimeUtc());
    observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    observation.altitudeDatum = GPSAltitudeDatum::Ellipsoid;
    health.updateObservation(observation);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QVERIFY(manager->gcsPositionUsable());

    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds{4999}));
    observation.position.setTimestamp(observation.position.timestamp().addSecs(utcJumpSeconds));
    health.updateObservation(observation);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QVERIFY(manager->gcsPositionUsable());

    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds{1}));
    QVERIFY(positioning->acceptedObservation(GPSObservation::PositionUse::RemoteID));
    QVERIFY(!positioning->acceptedObservation(GPSObservation::PositionUse::RemoteID, GPSSourceHealth::FRESHNESS_TIMEOUT));
    expectLogMessage("Vehicle.RemoteIDManager", QtWarningMsg, QRegularExpression(QStringLiteral("ground station position is out of date")));
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    verifyExpectedLogMessage();
    QVERIFY(!manager->gcsPositionUsable());
    observation.position.setTimestamp(QDateTime::currentDateTimeUtc());
    observation.monotonicTimestampUs = scheduler.nowUs();
    health.updateObservation(observation);
    QVERIFY(QMetaObject::invokeMethod(manager, "_sendMessages", Qt::DirectConnection));
    QVERIFY(manager->gcsPositionUsable());
}

UT_REGISTER_TEST(RemoteIDManagerTest, TestLabel::Integration, TestLabel::Vehicle)
