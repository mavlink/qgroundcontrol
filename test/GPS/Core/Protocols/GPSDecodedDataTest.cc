#include "GPSDecodedDataTest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

#include "GPSDecodedData.h"
#include "GPSReceiverReports.h"

void GPSDecodedDataTest::_unreportedPosition()
{
    const auto report = GPSDecodedData::position({}, {});
    QCOMPARE(report.navigation.timestampUs, uint64_t{0});
    QCOMPARE(report.navigation.utcTimeUs, uint64_t{0});
    QCOMPARE(report.navigation.fixType, GPSPositionReport::FixType::Unknown);
    QVERIFY(std::isnan(report.navigation.latitudeDegrees));
    QVERIFY(std::isnan(report.navigation.longitudeDegrees));
    QVERIFY(std::isnan(report.navigation.altitudeMslMeters));
    QVERIFY(std::isnan(report.navigation.altitudeEllipsoidMeters));
    QVERIFY(std::isnan(report.navigation.horizontalAccuracyMeters));
    QVERIFY(std::isnan(report.navigation.verticalAccuracyMeters));
    QVERIFY(std::isnan(report.navigation.horizontalDop));
    QVERIFY(std::isnan(report.navigation.verticalDop));
    QVERIFY(std::isnan(report.navigation.speedMetersPerSecond));
    QVERIFY(std::isnan(report.navigation.courseRadians));
    QVERIFY(!report.navigation.satellitesUsed.has_value());
    QCOMPARE(report.integrity.timestampUs, uint64_t{0});
    QCOMPARE(report.integrity.jamming.state, GPSIntegrityReport::JammingState::Unknown);
    QCOMPARE(report.integrity.spoofing.state, GPSIntegrityReport::SpoofingState::Unknown);
}

void GPSDecodedDataTest::_positionValues_data()
{
    QTest::addColumn<uint64_t>("timestamp");
    QTest::addColumn<uint64_t>("utcTime");
    QTest::addColumn<double>("latitude");
    QTest::addColumn<double>("longitude");
    QTest::addColumn<double>("altitudeMsl");
    QTest::addColumn<double>("altitudeEllipsoid");
    QTest::addColumn<float>("quality");
    const double unknown = std::numeric_limits<double>::quiet_NaN();
    QTest::newRow("below-sea-level") << uint64_t{123} << uint64_t{456} << 0.0 << -8.2 << -25.0 << 7.5 << 1.25f;
    QTest::newRow("explicit-zero") << uint64_t{0} << uint64_t{0} << 0.0 << 0.0 << 0.0 << 0.0 << 0.0f;
    QTest::newRow("precision-and-64-bit-time") << uint64_t{4'294'967'297} << uint64_t{1'726'000'000'123'456} << -47.123456789 << 179.987654321 << 12'345.123456789
                                               << 12'400.987654321 << 0.125f;
    QTest::newRow("msl-only") << uint64_t{123} << uint64_t{456} << 47.5 << 8.2 << -25.0 << unknown << 1.25f;
    QTest::newRow("ellipsoid-only") << uint64_t{123} << uint64_t{456} << 47.5 << 8.2 << unknown << 7.5 << 1.25f;
}

void GPSDecodedDataTest::_positionValues()
{
    QFETCH(uint64_t, timestamp);
    QFETCH(uint64_t, utcTime);
    QFETCH(double, latitude);
    QFETCH(double, longitude);
    QFETCH(double, altitudeMsl);
    QFETCH(double, altitudeEllipsoid);
    QFETCH(float, quality);
    GPSDecodedPosition source;
    source.navigation.timestampUs = timestamp;
    source.navigation.utcTimeUs = utcTime;
    source.navigation.latitudeDegrees = latitude;
    source.navigation.longitudeDegrees = longitude;
    source.navigation.altitudeMslMeters = altitudeMsl;
    source.navigation.altitudeEllipsoidMeters = altitudeEllipsoid;
    source.navigation.horizontalAccuracyMeters = quality;
    source.navigation.verticalAccuracyMeters = quality * 2;
    source.navigation.horizontalDop = quality * 3;
    source.navigation.verticalDop = quality * 4;
    GPSIntegrityReport diagnostic;
    diagnostic.timestampUs = 4'294'967'299;
    const auto report = GPSDecodedData::position(source, diagnostic);
    QCOMPARE(report.navigation.timestampUs, timestamp);
    QCOMPARE(report.navigation.utcTimeUs, utcTime);
    QCOMPARE(report.navigation.latitudeDegrees, latitude);
    QCOMPARE(report.navigation.longitudeDegrees, longitude);
    if (std::isnan(altitudeMsl)) {
        QVERIFY(std::isnan(report.navigation.altitudeMslMeters));
    } else {
        QCOMPARE(report.navigation.altitudeMslMeters, altitudeMsl);
    }
    if (std::isnan(altitudeEllipsoid)) {
        QVERIFY(std::isnan(report.navigation.altitudeEllipsoidMeters));
    } else {
        QCOMPARE(report.navigation.altitudeEllipsoidMeters, altitudeEllipsoid);
    }
    QCOMPARE(report.navigation.horizontalAccuracyMeters, quality);
    QCOMPARE(report.navigation.verticalAccuracyMeters, quality * 2);
    QCOMPARE(report.navigation.horizontalDop, quality * 3);
    QCOMPARE(report.navigation.verticalDop, quality * 4);
    QCOMPARE(report.integrity.timestampUs, diagnostic.timestampUs);
}

void GPSDecodedDataTest::_velocityValidity_data()
{
    QTest::addColumn<GPSPositionReport::FixType>("fix");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<float>("speed");
    QTest::addColumn<float>("course");
    QTest::newRow("no-fix-invalid") << GPSPositionReport::FixType::NoFix << false << 12.5f << 1.25f;
    QTest::newRow("no-fix-valid") << GPSPositionReport::FixType::NoFix << true << 12.5f << 1.25f;
    QTest::newRow("rtk-fixed-invalid") << GPSPositionReport::FixType::RTKFixed << false << 12.5f << 1.25f;
    QTest::newRow("rtk-fixed-valid") << GPSPositionReport::FixType::RTKFixed << true << 12.5f << 1.25f;
    QTest::newRow("stationary-north") << GPSPositionReport::FixType::Fix3D << true << 0.0f << 0.0f;
}

void GPSDecodedDataTest::_velocityValidity()
{
    QFETCH(GPSPositionReport::FixType, fix);
    QFETCH(bool, valid);
    QFETCH(float, speed);
    QFETCH(float, course);
    GPSDecodedPosition source;
    source.navigation.fixType = fix;
    source.velocityValid = valid;
    source.navigation.speedMetersPerSecond = speed;
    source.navigation.courseRadians = course;
    source.navigation.courseAccuracyRadians = 0.25f;
    source.navigation.velocityDownMetersPerSecond = -0.5f;
    const auto report = GPSDecodedData::position(source, {});
    if (valid) {
        QCOMPARE(report.navigation.speedMetersPerSecond, speed);
        QCOMPARE(report.navigation.courseRadians, course);
        QCOMPARE(report.navigation.courseAccuracyRadians, 0.25f);
        QCOMPARE(report.navigation.velocityDownMetersPerSecond, -0.5f);
    } else {
        QVERIFY(std::isnan(report.navigation.speedMetersPerSecond));
        QVERIFY(std::isnan(report.navigation.courseRadians));
        QVERIFY(std::isnan(report.navigation.courseAccuracyRadians));
        QVERIFY(std::isnan(report.navigation.velocityDownMetersPerSecond));
    }
}

void GPSDecodedDataTest::_fixTypes_data()
{
    QTest::addColumn<int>("native");
    QTest::addColumn<GPSPositionReport::FixType>("expected");
    using Fix = GPSPositionReport::FixType;
    QTest::newRow("unknown") << 0 << Fix::Unknown;
    QTest::newRow("none") << 1 << Fix::NoFix;
    QTest::newRow("2d") << 2 << Fix::Fix2D;
    QTest::newRow("3d") << 3 << Fix::Fix3D;
    QTest::newRow("differential") << 4 << Fix::Differential;
    QTest::newRow("rtk-float") << 5 << Fix::RTKFloat;
    QTest::newRow("rtk-fixed") << 6 << Fix::RTKFixed;
    QTest::newRow("reserved-7") << 7 << Fix::Unknown;
    QTest::newRow("extrapolated") << 8 << Fix::Extrapolated;
    QTest::newRow("reserved-9") << 9 << Fix::Unknown;
    QTest::newRow("reserved-255") << 255 << Fix::Unknown;
    QTest::newRow("negative") << -1 << Fix::Unknown;
    QTest::newRow("out-of-byte-range") << 256 << Fix::Unknown;
}

void GPSDecodedDataTest::_fixTypes()
{
    QFETCH(int, native);
    QFETCH(GPSPositionReport::FixType, expected);
    GPSDecodedPosition source;
    QCOMPARE(gpsFixQualityFromValue(native), expected);
    source.navigation.fixType = static_cast<GPSPositionReport::FixType>(native);
    QCOMPARE(GPSDecodedData::position(source, {}).navigation.fixType, expected);
}

void GPSDecodedDataTest::_integrityStates_data()
{
    QTest::addColumn<int>("native");
    QTest::addColumn<GPSIntegrityReport::JammingState>("jamming");
    QTest::addColumn<GPSIntegrityReport::SpoofingState>("spoofing");
    using Jamming = GPSIntegrityReport::JammingState;
    using Spoofing = GPSIntegrityReport::SpoofingState;
    QTest::newRow("unknown") << 0 << Jamming::Unknown << Spoofing::Unknown;
    QTest::newRow("ok") << 1 << Jamming::Ok << Spoofing::None;
    QTest::newRow("warning") << 2 << Jamming::Warning << Spoofing::Indicated;
    QTest::newRow("critical") << 3 << Jamming::Critical << Spoofing::Multiple;
    QTest::newRow("reserved-4") << 4 << Jamming::Unknown << Spoofing::Unknown;
    QTest::newRow("reserved-255") << 255 << Jamming::Unknown << Spoofing::Unknown;
    QTest::newRow("negative") << -1 << Jamming::Unknown << Spoofing::Unknown;
    QTest::newRow("out-of-byte-range") << 256 << Jamming::Unknown << Spoofing::Unknown;
}

void GPSDecodedDataTest::_integrityStates()
{
    QFETCH(int, native);
    QFETCH(GPSIntegrityReport::JammingState, jamming);
    QFETCH(GPSIntegrityReport::SpoofingState, spoofing);
    GPSIntegrityReport diagnostic;
    QCOMPARE(GPSIntegrityReport::jammingStateFromValue(native), jamming);
    QCOMPARE(GPSIntegrityReport::spoofingStateFromValue(native), spoofing);
    diagnostic.jamming.state = static_cast<GPSIntegrityReport::JammingState>(native);
    diagnostic.spoofing.state = static_cast<GPSIntegrityReport::SpoofingState>(native);
    diagnostic.jamming.timestampUs = 100;
    diagnostic.spoofing.timestampUs = 100;
    const auto integrity = GPSDecodedData::position({.navigation = {.timestampUs = 100}}, diagnostic).integrity;
    QCOMPARE(integrity.jamming.state, jamming);
    QCOMPARE(integrity.spoofing.state, spoofing);
}

void GPSDecodedDataTest::_integrityReceipts()
{
    GPSIntegrityReport diagnostic;
    diagnostic.timestampUs = 7'000'000;
    diagnostic.jamming.state = GPSIntegrityReport::JammingState::Critical;
    diagnostic.jamming.timestampUs = 1'000'000;
    diagnostic.spoofing.state = GPSIntegrityReport::SpoofingState::Indicated;
    diagnostic.spoofing.timestampUs = 7'000'000;
    const auto report = GPSDecodedData::position({.navigation = {.timestampUs = 7'000'000}}, diagnostic);
    QCOMPARE(report.integrity.jamming.state, GPSIntegrityReport::JammingState::Unknown);
    QCOMPARE(report.integrity.jamming.timestampUs, uint64_t{1'000'000});
    QCOMPARE(report.integrity.spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    QCOMPARE(report.integrity.spoofing.timestampUs, uint64_t{7'000'000});
    const auto earlierEpoch = GPSDecodedData::position({.navigation = {.timestampUs = 6'500'000}}, diagnostic);
    QCOMPARE(earlierEpoch.integrity.spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    QCOMPARE(earlierEpoch.integrity.jamming.state, GPSIntegrityReport::JammingState::Unknown);
    const auto delayedPublication = GPSDecodedData::position({.navigation = {.timestampUs = 6'500'000}}, diagnostic, 8'000'000);
    QCOMPARE(delayedPublication.integrity.spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    QCOMPARE(delayedPublication.integrity.jamming.timestampUs, uint64_t{1'000'000});

    QCOMPARE(report.integrity.freshAt(8'000'000).spoofing.state, GPSIntegrityReport::SpoofingState::Indicated);
    QCOMPARE(report.integrity.freshAt(12'000'000).spoofing.state, GPSIntegrityReport::SpoofingState::Unknown);
    const auto future = report.integrity.freshAt(6'500'000);
    QCOMPARE(future.spoofing.state, GPSIntegrityReport::SpoofingState::Unknown);
}

void GPSDecodedDataTest::_optionalValues_data()
{
    QTest::addColumn<uint8_t>("satellites");
    QTest::newRow("unreported") << uint8_t{255};
    QTest::newRow("explicit-zero") << uint8_t{0};
    QTest::newRow("reported") << uint8_t{18};
    QTest::newRow("largest-reported") << uint8_t{254};
}

void GPSDecodedDataTest::_optionalValues()
{
    QFETCH(uint8_t, satellites);
    const auto used = gpsSatellitesUsed(satellites);
    QCOMPARE(used.has_value(), satellites != 255);
    if (satellites != 255) {
        QCOMPARE(*used, satellites);
    }
}

void GPSDecodedDataTest::_satelliteCounts_data()
{
    QTest::addColumn<int>("nativeCount");
    QTest::addColumn<int>("expectedCount");
    constexpr int LIMIT = GPSSatellite::MAX_ID;
    QTest::newRow("empty") << 0 << 0;
    QTest::newRow("one") << 1 << 1;
    QTest::newRow("three-digits") << 129 << 129;
    QTest::newRow("limit") << LIMIT << LIMIT;
    QTest::newRow("above-limit") << (LIMIT + 1) << LIMIT;
    QTest::newRow("negative") << -1 << 0;
}

void GPSDecodedDataTest::_satelliteCounts()
{
    QFETCH(int, nativeCount);
    QFETCH(int, expectedCount);
    GPSDecodedSatellites source;
    auto* system = source.ensureConstellation(GPSConstellation::Unknown);
    QVERIFY(system);
    system->inViewTimestampUs = 4'294'967'297;
    system->inView = nativeCount;
    system->inUseTimestampUs = system->inViewTimestampUs;
    system->inUse = nativeCount;
    GPSDecodedData::SatelliteCounts counts;
    const auto report = counts.update(source, system->inViewTimestampUs);
    QCOMPARE(report.timestampUs, system->inViewTimestampUs);
    QCOMPARE(report.inView, std::optional<int>{expectedCount});
    QCOMPARE(report.used, std::optional<int>{expectedCount});
}

void GPSDecodedDataTest::_satelliteSnapshotScopes()
{
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites whole;
    auto* gps = whole.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(gps);
    gps->inViewTimestampUs = 100;
    gps->inView = 1;
    gps->inUseTimestampUs = 100;
    gps->inUse = 0;
    auto* sbas = whole.ensureConstellation(GPSConstellation::SBAS);
    QVERIFY(sbas);
    sbas->inViewTimestampUs = 100;
    sbas->inView = 1;
    auto* glonass = whole.ensureConstellation(GPSConstellation::GLONASS);
    QVERIFY(glonass);
    glonass->inViewTimestampUs = 100;
    glonass->inView = 1;
    auto report = counts.update(whole, 100);
    QCOMPARE(report.timestampUs, uint64_t{100});
    QCOMPARE(report.inView, std::optional<int>{3});
    QVERIFY(!report.used);

    GPSDecodedSatellites scoped;
    scoped.fullSnapshot = false;
    glonass = scoped.ensureConstellation(GPSConstellation::GLONASS);
    QVERIFY(glonass);
    glonass->inViewTimestampUs = 200;
    glonass->inView = 1;
    glonass->inUseTimestampUs = 200;
    glonass->inUse = 1;
    report = counts.update(scoped, 200);
    QCOMPARE(report.timestampUs, uint64_t{200});
    QCOMPARE(report.inView, std::optional<int>{3});
    QVERIFY(!report.used);

    scoped = {};
    scoped.fullSnapshot = false;
    auto* galileo = scoped.ensureConstellation(GPSConstellation::Galileo);
    QVERIFY(galileo);
    galileo->inViewTimestampUs = 300;
    galileo->inView = 0;
    report = counts.update(scoped, 300);
    QCOMPARE(report.timestampUs, uint64_t{300});
    QCOMPARE(report.inView, std::optional<int>{3});
    scoped.constellations[0].constellation = GPSConstellation::GLONASS;
    report = counts.update(scoped, 300);
    QCOMPARE(report.inView, std::optional<int>{2});

    whole = {};
    galileo = whole.ensureConstellation(GPSConstellation::Galileo);
    QVERIFY(galileo);
    galileo->inViewTimestampUs = 400;
    galileo->inView = 1;
    galileo->inUseTimestampUs = 400;
    galileo->inUse = 0;
    report = counts.update(whole, 400);
    QCOMPARE(report.inView, std::optional<int>{1});
    QCOMPARE(report.used, std::optional<int>{0});

    whole = {};
    auto* empty = whole.ensureConstellation(GPSConstellation::Unknown);
    QVERIFY(empty);
    empty->inViewTimestampUs = 600;
    empty->inView = 0;
    report = counts.update(whole, 600);
    QCOMPARE(report.inView, std::optional<int>{0});
    QCOMPARE(report.used, std::optional<int>{0});
}

void GPSDecodedDataTest::_satelliteSnapshotReceipts_data()
{
    QTest::addColumn<uint64_t>("receipt");
    QTest::addColumn<bool>("accepted");
    QTest::newRow("missing") << uint64_t{0} << false;
    QTest::newRow("older") << uint64_t{199} << false;
    QTest::newRow("same-read") << uint64_t{200} << true;
    QTest::newRow("newer") << uint64_t{201} << true;
    QTest::newRow("future") << uint64_t{202} << false;
}

void GPSDecodedDataTest::_satelliteSnapshotReceipts()
{
    QFETCH(uint64_t, receipt);
    QFETCH(bool, accepted);
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites initial;
    initial.constellations = {
        {.constellation = GPSConstellation::GPS,
         .inViewTimestampUs = 200,
         .inView = 1,
         .inUseTimestampUs = 200,
         .inUse = 1,
         .satellites = {{GPSConstellation::GPS, 5}},
         .usedIds = {5}},
    };
    const auto before = counts.update(initial, 200);
    GPSDecodedSatellites replacement;
    replacement.constellations = {
        {.constellation = GPSConstellation::Galileo, .inViewTimestampUs = receipt, .inView = 2, .satellites = {}, .usedIds = {}},
    };
    const auto after = counts.update(replacement, 201);
    if (accepted) {
        QCOMPARE(after.timestampUs, receipt);
        QCOMPARE(after.inView, std::optional<int>{2});
        QCOMPARE(after.constellations, (QList<GPSConstellationCount>{{GPSConstellation::Galileo, 2, std::nullopt}}));
    } else {
        QCOMPARE(after, before);
    }
}

void GPSDecodedDataTest::_invalidSatelliteSnapshot()
{
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites snapshot;
    snapshot.constellations = {
        {.constellation = GPSConstellation::GPS, .inViewTimestampUs = 100, .inView = 1, .satellites = {{GPSConstellation::GPS, 2}}, .usedIds = {}},
    };
    const auto before = counts.update(snapshot, 100);
    QCOMPARE(counts.update(GPSDecodedSatellites{}, 101), before);

    // An invalid receipt on the second system must not leave a partial replacement.
    snapshot.constellations.first().inViewTimestampUs = 101;
    snapshot.constellations.append(
        {.constellation = GPSConstellation::Galileo, .inViewTimestampUs = 101, .inView = 2, .inUseTimestampUs = 102, .inUse = 1, .satellites = {}, .usedIds = {1}});
    QCOMPARE(counts.update(snapshot, 101), before);
    constexpr uint64_t LIFETIME_US = std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count();
    QCOMPARE(counts.update(snapshot, 102 + LIFETIME_US), GPSSatelliteReport{});
}

void GPSDecodedDataTest::_satelliteSnapshotBounds()
{
    constexpr int COUNT = 129;
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites full;
    auto* gps = full.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(gps);
    gps->inViewTimestampUs = 4'294'967'296;
    gps->inView = COUNT;
    gps->inUseTimestampUs = gps->inViewTimestampUs;
    gps->inUse = COUNT;
    for (uint16_t id = COUNT; id > 0; --id) {
        gps->satellites.append({GPSConstellation::GPS, id});
    }
    QCOMPARE(counts.update(full, gps->inViewTimestampUs).inView, std::optional<int>{COUNT});
    GPSDecodedSatellites extra;
    extra.fullSnapshot = false;
    auto* galileo = extra.ensureConstellation(GPSConstellation::Galileo);
    QVERIFY(galileo);
    galileo->inViewTimestampUs = 4'294'967'297;
    galileo->inView = 1;
    galileo->inUseTimestampUs = galileo->inViewTimestampUs;
    galileo->inUse = 1;
    galileo->satellites.append({GPSConstellation::Galileo, 1});
    const auto report = counts.update(extra, galileo->inViewTimestampUs);
    QCOMPARE(report.satellites.size(), COUNT + 1);
    QCOMPARE(report.satellites.first().id, 1);
    QCOMPARE(report.satellites[COUNT - 1].id, COUNT);
    QCOMPARE(report.satellites.last().constellation, GPSConstellation::Galileo);
    QCOMPARE(report.constellations.size(), 2);
    QCOMPARE(report.inView, std::optional<int>{COUNT + 1});
    QCOMPARE(report.timestampUs, galileo->inViewTimestampUs);
    full = {};
    auto* emptyGps = full.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(emptyGps);
    emptyGps->inViewTimestampUs = galileo->inViewTimestampUs + 1;
    QCOMPARE(counts.update(full, emptyGps->inViewTimestampUs).inView, std::optional<int>{0});
}

void GPSDecodedDataTest::_satelliteSnapshotExpiry()
{
    constexpr uint64_t SECOND_US = 1'000'000;
    constexpr uint64_t LIFETIME_US = std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count();
    GPSDecodedData::SatelliteCounts state;
    GPSDecodedSatellites gps;
    gps.fullSnapshot = false;
    auto* gpsGroup = gps.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(gpsGroup);
    const uint64_t gpsReceipt = SECOND_US;
    gpsGroup->inViewTimestampUs = gpsReceipt;
    gpsGroup->inView = 1;
    gpsGroup->inUseTimestampUs = gpsReceipt;
    gpsGroup->inUse = 0;
    state.update(gps, gpsReceipt);
    GPSDecodedSatellites glonass;
    glonass.fullSnapshot = false;
    auto* glonassGroup = glonass.ensureConstellation(GPSConstellation::GLONASS);
    QVERIFY(glonassGroup);
    glonassGroup->inViewTimestampUs = gpsReceipt + 3 * SECOND_US;
    glonassGroup->inView = 1;
    glonassGroup->inUseTimestampUs = gpsReceipt + 3 * SECOND_US;
    glonassGroup->inUse = 1;
    auto snapshot = state.update(glonass, gpsReceipt + 3 * SECOND_US);
    QCOMPARE(snapshot.inView, std::optional<int>{2});
    QCOMPARE(snapshot.used, std::optional<int>{1});
    QCOMPARE(snapshot.constellations, (QList<GPSConstellationCount>{{GPSConstellation::GPS, 1, 0}, {GPSConstellation::GLONASS, 1, 1}}));

    // A constellation leaves the list when its view expires, as it leaves the totals.
    const uint64_t gpsExpiry = gpsReceipt + LIFETIME_US;
    glonassGroup->inViewTimestampUs = gpsExpiry;
    glonassGroup->inUseTimestampUs = gpsExpiry;
    snapshot = state.update(glonass, gpsExpiry);
    QCOMPARE(snapshot.inView, std::optional<int>{1});
    QCOMPARE(snapshot.used, std::optional<int>{1});
    QCOMPARE(snapshot.constellations, (QList<GPSConstellationCount>{{GPSConstellation::GLONASS, 1, 1}}));
    QCOMPARE(state.update(gps, gpsExpiry).inView, std::optional<int>{1});  // Expired receipts cannot resurrect a view.
    gpsGroup->inViewTimestampUs = gpsExpiry + 1;
    gpsGroup->inUseTimestampUs = 0;
    gpsGroup->inUse.reset();
    snapshot = state.update(gps, gpsExpiry + 1);
    QCOMPARE(snapshot.inView, std::optional<int>{2});
    QVERIFY(!snapshot.used);

    GPSDecodedSatellites usage;
    usage.fullSnapshot = false;
    auto* usageGroup = usage.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(usageGroup);
    const uint64_t usageReceipt = gpsExpiry + SECOND_US;
    usageGroup->inUseTimestampUs = usageReceipt;
    usageGroup->inUse = 1;
    GPSDecodedData::SatelliteCounts usageOnly;
    const auto unavailableView = usageOnly.update(usage, usageReceipt);
    QCOMPARE(unavailableView.timestampUs, uint64_t{0});
    QVERIFY(!unavailableView.inView);
    snapshot = state.update(usage, usageReceipt);
    QCOMPARE(snapshot.used, std::optional<int>{2});
    gpsGroup->inViewTimestampUs = usageReceipt + SECOND_US / 2;
    snapshot = state.update(gps, usageReceipt + SECOND_US / 2);
    QCOMPARE(snapshot.used, std::optional<int>{2});
    gpsGroup->inViewTimestampUs = usageReceipt + LIFETIME_US;
    snapshot = state.update(gps, usageReceipt + LIFETIME_US);
    QCOMPARE(snapshot.inView, std::optional<int>{1});
    QVERIFY(!snapshot.used);
    // The used count expired on its own receipt, ahead of the view it belongs to.
    QCOMPARE(snapshot.constellations, (QList<GPSConstellationCount>{{GPSConstellation::GPS, 1, std::nullopt}}));
    gpsGroup->inView = 0;
    ++gpsGroup->inViewTimestampUs;
    QCOMPARE(state.update(gps, gpsGroup->inViewTimestampUs).inView, std::optional<int>{0});
    QVERIFY(!state.expire(gpsGroup->inViewTimestampUs + LIFETIME_US - 1));
    const auto expired = state.expire(gpsGroup->inViewTimestampUs + LIFETIME_US);
    QVERIFY(expired);
    QVERIFY(!expired->inView);
    QVERIFY(!state.expire(gpsGroup->inViewTimestampUs + LIFETIME_US + SECOND_US));

    gpsGroup->inViewTimestampUs += LIFETIME_US + 2 * SECOND_US;
    gpsGroup->inView = 1;
    QCOMPARE(state.update(gps, gpsGroup->inViewTimestampUs).constellations.size(), 1);
    const auto gone = state.expire(gpsGroup->inViewTimestampUs + LIFETIME_US);
    QVERIFY(gone);
    QVERIFY(!gone->inView);
    QVERIFY(gone->constellations.isEmpty());
    QVERIFY(!state.expire(gpsGroup->inViewTimestampUs + LIFETIME_US + 1));
}

void GPSDecodedDataTest::_satelliteReceipts()
{
    constexpr uint64_t NOW = 10'000'000;
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites gps;
    gps.fullSnapshot = false;
    auto* group = gps.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(group);
    group->inViewTimestampUs = NOW;
    group->inView = 2;
    group->inUseTimestampUs = NOW;
    group->inUse = 1;
    QCOMPARE(counts.update(gps, NOW).used, std::optional<int>{1});

    // An older count does not replace a newer one, and a count received in the future is ignored.
    group->inViewTimestampUs = NOW - 1;
    group->inView = 3;
    group->inUseTimestampUs = NOW + 1;
    group->inUse = 2;
    auto report = counts.update(gps, NOW);
    QCOMPARE(report.timestampUs, NOW);
    QCOMPARE(report.inView, std::optional<int>{2});
    QCOMPARE(report.used, std::optional<int>{1});

    // A used receipt without a count makes the used count unknown.
    group->inViewTimestampUs = 0;
    group->inUseTimestampUs = NOW + 1;
    group->inUse.reset();
    report = counts.update(gps, NOW + 1);
    QCOMPARE(report.inView, std::optional<int>{2});
    QVERIFY(!report.used);
}

void GPSDecodedDataTest::_satelliteUsageCombination()
{
    GPSDecodedData::SatelliteCounts counts;
    auto countOnly = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 100, .usedCount = 12}, 100);
    QVERIFY(!countOnly.inView);
    QCOMPARE(countOnly.used, std::optional<int>{12});

    GPSDecodedSatellites view;
    auto* gps = view.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(gps);
    gps->inViewTimestampUs = 200;
    gps->inView = 4;
    auto report = counts.update(view, 200);
    QCOMPARE(report.inView, std::optional<int>{4});
    QCOMPARE(report.used, std::optional<int>{12});

    gps->inViewTimestampUs = 300;
    gps->inUseTimestampUs = 300;
    gps->inUse = 2;
    report = counts.update(view, 300);
    QCOMPARE(report.inView, std::optional<int>{4});
    QCOMPARE(report.used, std::optional<int>{2});

    // A count-only report that disagrees with the known constellation sum does not replace it.
    countOnly = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 400, .usedCount = 7}, 400);
    QCOMPARE(countOnly.inView, std::optional<int>{4});
    QCOMPARE(countOnly.used, std::optional<int>{2});

    // It stands in again once the constellation in view lacks its used count.
    gps->inViewTimestampUs = 500;
    gps->inUseTimestampUs = 500;
    gps->inUse.reset();
    report = counts.update(view, 500);
    QCOMPARE(report.inView, std::optional<int>{4});
    QCOMPARE(report.used, std::optional<int>{7});

    countOnly = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 600}, 600);
    QCOMPARE(countOnly.inView, std::optional<int>{4});
    QVERIFY(!countOnly.used);

    gps->inViewTimestampUs = 700;
    gps->inView = 0;
    gps->inUseTimestampUs = 0;
    report = counts.update(view, 700);
    QCOMPARE(report.inView, std::optional<int>{0});
    QCOMPARE(report.used, std::optional<int>{0});
}

void GPSDecodedDataTest::_partialSatelliteView()
{
    GPSDecodedData::SatelliteCounts counts;
    counts.update(GPSDecodedSatelliteUsage{.timestampUs = 100, .usedCount = 7}, 100);
    GPSDecodedSatellites delta;
    delta.fullSnapshot = false;
    delta.constellations = {
        {.constellation = GPSConstellation::GPS, .inViewTimestampUs = 200, .inView = 9, .inUseTimestampUs = 200, .inUse = 4, .satellites = {}, .usedIds = {1, 2, 3, 4}},
        {.constellation = GPSConstellation::Galileo, .inUseTimestampUs = 200, .inUse = 3, .satellites = {}, .usedIds = {1, 2, 3}},
    };
    // Galileo's GSA arrived before its GSV. The GPS subtotal is not the receiver total.
    auto report = counts.update(delta, 200);
    QCOMPARE(report.used, std::optional<int>{7});
    QCOMPARE(report.inView, std::optional<int>{9});
    QCOMPARE(report.constellations, (QList<GPSConstellationCount>{{GPSConstellation::GPS, 9, 4}}));

    // A receiver-wide update still applies until the missing view arrives.
    QCOMPARE(counts.update(GPSDecodedSatelliteUsage{.timestampUs = 300, .usedCount = 8}, 300).used, std::optional<int>{8});
    delta.constellations = {{.constellation = GPSConstellation::Galileo, .inViewTimestampUs = 400, .inView = 6, .satellites = {}, .usedIds = {}}};
    report = counts.update(delta, 400);
    QCOMPARE(report.used, std::optional<int>{7});
    QCOMPARE(report.inView, std::optional<int>{15});
    QCOMPARE(report.constellations.size(), 2);

    // Zero usage without a view (e.g. SBAS alongside GPS) does not invalidate a complete sum.
    delta.constellations = {{.constellation = GPSConstellation::SBAS, .inUseTimestampUs = 500, .inUse = 0, .satellites = {}, .usedIds = {}}};
    QCOMPARE(counts.update(delta, 500).used, std::optional<int>{7});
}

void GPSDecodedDataTest::_satelliteUsageReset()
{
    GPSDecodedData::SatelliteCounts counts;
    counts.update(GPSDecodedSatelliteUsage{.timestampUs = 200, .usedCount = 0}, 200);
    GPSDecodedSatellites delta;
    delta.fullSnapshot = false;
    auto* gps = delta.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(gps);
    gps->inViewTimestampUs = 300;
    gps->inView = 1;
    gps->satellites.append({GPSConstellation::GPS, 5});
    gps->inUseTimestampUs = 100;
    gps->inUse = 1;
    gps->usedIds = {5};
    const auto lost = counts.update(delta, 300);
    QCOMPARE(lost.used, std::optional<int>{0});
    QCOMPARE(lost.satellites.size(), 1);
    QCOMPARE(lost.satellites.first().use, GPSSatellite::Use::Unused);

    const auto recovered = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 400, .usedCount = 7}, 400);
    QCOMPARE(recovered.used, std::optional<int>{7});
    QCOMPARE(recovered.satellites.first().use, GPSSatellite::Use::Unknown);
    gps->inUseTimestampUs = 500;
    const auto fresh = counts.update(delta, 500);
    QCOMPARE(fresh.used, std::optional<int>{1});
    QCOMPARE(fresh.satellites.first().use, GPSSatellite::Use::Used);
}

void GPSDecodedDataTest::_satelliteUsageOrder()
{
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites delta;
    delta.fullSnapshot = false;
    delta.constellations = {
        {.constellation = GPSConstellation::GPS,
         .inViewTimestampUs = 100,
         .inView = 1,
         .inUseTimestampUs = 100,
         .inUse = 1,
         .satellites = {{GPSConstellation::GPS, 5}},
         .usedIds = {5}},
    };
    const GPSDecodedSatelliteUsage loss{.timestampUs = 100, .usedCount = 0};
    QCOMPARE(counts.update(delta, 100).used, std::optional<int>{1});
    QCOMPARE(counts.update(loss, 100).used, std::optional<int>{0});
    const auto recovered = counts.update(delta, 100);
    QCOMPARE(recovered.used, std::optional<int>{1});
    QCOMPARE(recovered.satellites.first().use, GPSSatellite::Use::Used);
    const auto lost = counts.update(loss, 100);
    QCOMPARE(lost.used, std::optional<int>{0});
    QCOMPARE(lost.satellites.first().use, GPSSatellite::Use::Unused);
}

void GPSDecodedDataTest::_repeatedZeroUsage()
{
    GPSDecodedData::SatelliteCounts counts;
    GPSDecodedSatellites view;
    view.constellations = {
        {.constellation = GPSConstellation::GPS, .inViewTimestampUs = 100, .inView = 1, .satellites = {{GPSConstellation::GPS, 5}}, .usedIds = {}},
    };
    counts.update(view, 100);
    const auto lost = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 101, .usedCount = 0}, 101);
    const auto repeated = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 102, .usedCount = 0}, 102);
    QCOMPARE(repeated.satellites.size(), 1);
    QVERIFY(repeated.satellites.isSharedWith(lost.satellites));
    constexpr uint64_t LIFETIME_US = std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count();
    const auto expired = counts.expire(101 + LIFETIME_US);
    QVERIFY(expired);
    QVERIFY(!expired->inView);
    QCOMPARE(expired->used, std::optional<int>{0});
}

void GPSDecodedDataTest::_satelliteUsageExpiryFallback()
{
    constexpr uint64_t LIFETIME_US = std::chrono::microseconds(GPSDecodedData::SatelliteCounts::FRESHNESS_TIMEOUT).count();
    GPSDecodedData::SatelliteCounts counts;
    auto countOnly = counts.update(GPSDecodedSatelliteUsage{.timestampUs = 500'000, .usedCount = 9}, 500'000);
    QVERIFY(!countOnly.inView);
    QCOMPARE(countOnly.used, std::optional<int>{9});

    GPSDecodedSatellites view;
    auto* gps = view.ensureConstellation(GPSConstellation::GPS);
    QVERIFY(gps);
    gps->inViewTimestampUs = 1'000'000;
    gps->inView = 3;
    auto report = counts.update(view, 1'000'000);
    QCOMPARE(report.inView, std::optional<int>{3});
    QCOMPARE(report.used, std::optional<int>{9});

    // A newer view must not keep an older GGA usage count alive after the receiver goes silent.
    QVERIFY(!counts.expire(LIFETIME_US + 499'999));
    const auto staleUsage = counts.expire(LIFETIME_US + 500'000);
    QVERIFY(staleUsage);
    QCOMPARE(staleUsage->inView, std::optional<int>{3});
    QVERIFY(!staleUsage->used);

    // A fresh count survives expiry of the view until its own deadline.
    counts.update(GPSDecodedSatelliteUsage{.timestampUs = LIFETIME_US + 900'000, .usedCount = 7}, LIFETIME_US + 900'000);
    const auto expired = counts.expire(LIFETIME_US + 1'000'000);
    QVERIFY(expired);
    QVERIFY(!expired->inView);
    QCOMPARE(expired->used, std::optional<int>{7});
    const auto silent = counts.expire(2 * LIFETIME_US + 900'000);
    QVERIFY(silent);
    QVERIFY(!silent->used);
    QVERIFY(!counts.expire(2 * LIFETIME_US + 900'001));
}

UT_REGISTER_TEST_LIGHTWEIGHT(GPSDecodedDataTest, TestLabel::Unit)
