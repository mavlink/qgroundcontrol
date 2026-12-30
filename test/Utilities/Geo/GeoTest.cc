#include "GeoTest.h"

#include <QtCore/QtNumeric>
#include <QtTest/QTest>

#include "Benchmarking.h"
#include "CoordinateUnits.h"
#include "Geodesy.h"
#include "GeoidHeight.h"
#include "GeomagneticField.h"
#include "PropertyTesting.h"
#include "UnitTestCoords.h"
#include "UnitTestMath.h"

void GeoTest::_degreesE7_data()
{
    QTest::addColumn<int32_t>("value");
    QTest::newRow("zero") << int32_t{0};
    QTest::newRow("largest") << int32_t{1800000000};
    QTest::newRow("smallest") << int32_t{-1800000000};
    // Multiplying its degrees by 1e7 gives slightly less, which truncation would turn into 458090959.
    QTest::newRow("rounded") << int32_t{458090960};
}

void GeoTest::_degreesE7()
{
    QFETCH(int32_t, value);
    QCOMPARE(CoordinateUnits::degreesToE7(CoordinateUnits::degreesFromE7(value)), value);
}

void GeoTest::_coordinateRounding()
{
    for (const int sign : {-1, 1}) {
        const double degrees = sign * 1.5e-7;
        QCOMPARE(CoordinateUnits::degreesToE7(degrees), sign * 2);
        QCOMPARE(CoordinateUnits::truncatedDegreesToE7(degrees), sign);
        // Only the double nearest to 89.9999999 truncates back to the same value.
        QCOMPARE(CoordinateUnits::truncatedDegreesToE7(CoordinateUnits::degreesFromE7(sign * 899999999)), sign * 899999999);
        QCOMPARE(CoordinateUnits::metersFromMillimeters(sign * 1234), sign * 1.234);
        QCOMPARE(CoordinateUnits::roundedToMillimeters(sign * 1.2346), sign * 1.235);
    }
}

void GeoTest::_geomagneticField_data()
{
    QTest::addColumn<QGeoCoordinate>("coordinate");
    QTest::addColumn<QDate>("date");
    QTest::addColumn<std::optional<GeomagneticField>>("expected");
    // From the test values NOAA publishes with the World Magnetic Model 2025.
    QTest::newRow("west") << QGeoCoordinate(-13, -59) << QDate(2027, 7, 2) << std::optional(GeomagneticField{-17.49, {22401, -6112}});
    QTest::newRow("east") << QGeoCoordinate(-50, -103) << QDate(2025, 1, 1) << std::optional(GeomagneticField{27.96, {22106, -31438}});
    QTest::newRow("magnetic-pole") << QGeoCoordinate(89, -121) << QDate(2025, 1, 1) << std::optional<GeomagneticField>();
    QTest::newRow("no-position") << QGeoCoordinate() << QDate(2025, 1, 1) << std::optional<GeomagneticField>();
}

void GeoTest::_geomagneticField()
{
    QFETCH(QGeoCoordinate, coordinate);
    QFETCH(QDate, date);
    QFETCH(std::optional<GeomagneticField>, expected);
    const auto field = geomagneticField(coordinate, QDateTime(date, QTime(0, 0), QTimeZone::UTC));
    QCOMPARE(field.has_value(), expected.has_value());
    if (expected) {
        QCOMPARE_LT(qAbs(field->declination - expected->declination), 0.05);
        // NOAA's values are for up to 3 km above sea level.
        QCOMPARE_LT(qAbs(field->strength.horizontal - expected->strength.horizontal), 100);
        QCOMPARE_LT(qAbs(field->strength.down - expected->strength.down), 100);
    }
}

void GeoTest::_magneticDisturbance_data()
{
    QTest::addColumn<MagneticFieldStrength>("measured");
    QTest::addColumn<bool>("matches");
    QTest::newRow("small-error") << MagneticFieldStrength{24000, 42000} << true;
    // Measured on tablets whose headings were wrong. The first two rated their compass as fully calibrated.
    QTest::newRow("weak-on-desk") << MagneticFieldStrength{7200, 41400} << false;
    QTest::newRow("strong-indoors") << MagneticFieldStrength{34000, 48300} << false;
    QTest::newRow("uncalibrated-sensor") << MagneticFieldStrength{39700, 3500} << false;
    QTest::newRow("unknown") << MagneticFieldStrength{} << false;
}

void GeoTest::_magneticDisturbance()
{
    QFETCH(MagneticFieldStrength, measured);
    const GeomagneticField earth{.strength = {.horizontal = 21800, .down = 44600}};
    QTEST(earth.matches(measured), "matches");
}

void GeoTest::_geoidHeight_test_data()
{
    QTest::addColumn<QGeoCoordinate>("coordinate");
    QTest::addColumn<std::optional<double>>("expected");
    // The example of GeographicLib's GeoidEval, then points around the world
    QTest::newRow("timbuktu") << QGeoCoordinate(16.775833, -3.009444) << std::optional(28.71);
    QTest::newRow("zurich") << QGeoCoordinate(47, 8) << std::optional(48.38);
    QTest::newRow("seattle") << QGeoCoordinate(47, -122) << std::optional(-20.16);
    QTest::newRow("antimeridian") << QGeoCoordinate(0, 180) << geoidHeight(QGeoCoordinate(0, -180));
    QTest::newRow("no-position") << QGeoCoordinate() << std::optional<double>();
}

void GeoTest::_geoidHeight_test()
{
    QFETCH(QGeoCoordinate, coordinate);
    QFETCH(std::optional<double>, expected);
    const auto height = geoidHeight(coordinate);
    QCOMPARE(height.has_value(), expected.has_value());
    if (expected) {
        QCOMPARE_FUZZY(*height, *expected, 0.1);
    }
}

void GeoTest::_convertGeoToNed_test()
{
    const QGeoCoordinate coord(47.364869, 8.594398, 0.0);
    // Expected values from WGS84 ellipsoidal model (LocalCartesian)
    const double expectedX = -1280.954612;
    const double expectedY = 3497.196961;
    const double expectedZ = 1.085830;
    double x = 0., y = 0., z = 0.;
    Geodesy::convertGeoToNed(coord, m_origin, x, y, z);
    // Use 0.01m tolerance (instead of default epsilon) because the WGS84 ellipsoidal
    // model and reference implementation can differ at the centimeter level due to
    // numerical precision and model approximations.
    QCOMPARE_FUZZY(x, expectedX, 0.01);
    QCOMPARE_FUZZY(y, expectedY, 0.01);
    QCOMPARE_FUZZY(z, expectedZ, 0.01);
}

void GeoTest::_convertGeoToNedAtOrigin_test()
{
    QGeoCoordinate coord(m_origin);
    coord.setAltitude(10.);  // offset altitude to test z
    const double expectedX = 0.;
    const double expectedY = 0.;
    const double expectedZ = -10.;
    double x = 0., y = 0., z = 0.;
    Geodesy::convertGeoToNed(coord, m_origin, x, y, z);
    QCOMPARE_FUZZY(x, expectedX, 0.00001);
    QCOMPARE_FUZZY(y, expectedY, 0.00001);
    QCOMPARE_FUZZY(z, expectedZ, 0.00001);
}

void GeoTest::_convertNedToGeo_test()
{
    // Use values from WGS84 ellipsoidal model
    const double x = -1280.954612;
    const double y = 3497.196961;
    const double z = 1.085830;
    QGeoCoordinate coord(0, 0, 0);
    Geodesy::convertNedToGeo(x, y, z, m_origin, coord);
    QVERIFY(coord.isValid());
    QCOMPARE_FUZZY(coord.latitude(), 47.364869, 0.00001);
    QCOMPARE_FUZZY(coord.longitude(), 8.594398, 0.00001);
    QCOMPARE_FUZZY(coord.altitude(), 0.0, 0.01);
}

void GeoTest::_convertNedToGeoAtOrigin_test()
{
    const double x = 0.0;
    const double y = 0.0;
    const double z = 0.0;
    QGeoCoordinate coord(0, 0, 0);
    Geodesy::convertNedToGeo(x, y, z, m_origin, coord);
    QVERIFY(coord.isValid());
    QCOMPARE_FUZZY(coord.latitude(), m_origin.latitude(), 0.00001);
    QCOMPARE_FUZZY(coord.longitude(), m_origin.longitude(), 0.00001);
    QCOMPARE_FUZZY(coord.altitude(), m_origin.altitude(), 0.00001);
}

void GeoTest::_convertGeoToUTM_test()
{
    const QGeoCoordinate coord(m_origin);
    double easting = 0.;
    double northing = 0.;
    const int zone = Geodesy::convertGeoToUTM(coord, easting, northing);
    QCOMPARE(zone, 32);
    QCOMPARE_FUZZY(easting, 465886.092246, 0.00001);
    QCOMPARE_FUZZY(northing, 5247092.44892, 0.00001);
}

void GeoTest::_convertGeoToUTMOutsideUTM_test_data()
{
    QTest::addColumn<double>("latitude");
    QTest::addColumn<double>("longitude");

    QTest::newRow("north-polar") << 85.0 << 10.0;
    QTest::newRow("south-polar") << -81.0 << 10.0;
    QTest::newRow("invalid") << qQNaN() << qQNaN();
}

void GeoTest::_convertGeoToUTMOutsideUTM_test()
{
    QFETCH(double, latitude);
    QFETCH(double, longitude);

    double easting = -1.;
    double northing = -2.;
    QCOMPARE(Geodesy::convertGeoToUTM(QGeoCoordinate(latitude, longitude), easting, northing), 0);
    QCOMPARE(easting, -1.);
    QCOMPARE(northing, -2.);
}

void GeoTest::_convertUTMToGeo_test()
{
    const double easting = 465886.092246;
    const double northing = 5247092.44892;
    const int zone = 32;
    const bool southhemi = false;
    QGeoCoordinate coord(0, 0, 123.5);
    const bool result = Geodesy::convertUTMToGeo(easting, northing, zone, southhemi, coord);
    QVERIFY(result);
    QVERIFY_COORDS_NEAR(coord, m_origin, 0.75);
    // The altitude is the caller's: the shapefile loader relies on a coordinate without one staying without one
    QCOMPARE(coord.altitude(), 123.5);
    QGeoCoordinate withoutAltitude;
    QVERIFY(Geodesy::convertUTMToGeo(easting, northing, zone, southhemi, withoutAltitude));
    QCOMPARE(withoutAltitude.type(), QGeoCoordinate::Coordinate2D);

    // GeographicLib gives NaN for these instead of throwing
    const QGeoCoordinate original(1.0, 2.0, 3.0);
    QGeoCoordinate unchanged(original);
    QVERIFY(!Geodesy::convertUTMToGeo(qQNaN(), northing, zone, southhemi, unchanged));
    QVERIFY(!Geodesy::convertUTMToGeo(easting, qQNaN(), zone, southhemi, unchanged));
    QCOMPARE(unchanged, original);
}

void GeoTest::_convertGeoToMGRS_test()
{
    const QGeoCoordinate coord(m_origin);
    const QString result = Geodesy::convertGeoToMGRS(coord);
    QCOMPARE(result, "32TMT 65886 47092");
}

void GeoTest::_convertMGRSToGeo_test()
{
    const QString mgrs("32T MT 65886 47092");
    QGeoCoordinate coord(0, 0, 123.5);
    const bool result = Geodesy::convertMGRSToGeo(mgrs, coord);
    QVERIFY(result);
    QVERIFY_COORDS_NEAR(coord, m_origin, 0.75);
    QCOMPARE(coord.altitude(), 123.5);
    QGeoCoordinate withoutAltitude;
    QVERIFY(Geodesy::convertMGRSToGeo(mgrs, withoutAltitude));
    QCOMPARE(withoutAltitude.type(), QGeoCoordinate::Coordinate2D);
}

void GeoTest::_convertMGRSToGeoInvalid_test_data()
{
    QTest::addColumn<QString>("mgrs");

    QTest::newRow("grid zone only") << QStringLiteral("32T");
    QTest::newRow("100 km square only") << QStringLiteral("32T MT");
    QTest::newRow("polar zone only") << QStringLiteral("A");
    // GeographicLib reads these as its "INVALID" result and does not throw
    QTest::newRow("invalid keyword") << QStringLiteral("INVALID");
    QTest::newRow("invalid prefix") << QStringLiteral(" inv 12345 ");
    QTest::newRow("empty") << QString();
}

void GeoTest::_convertMGRSToGeoInvalid_test()
{
    QFETCH(QString, mgrs);

    const QGeoCoordinate original(1.0, 2.0, 3.0);
    QGeoCoordinate coord(original);
    QVERIFY(!Geodesy::convertMGRSToGeo(mgrs, coord));
    QCOMPARE(coord, original);
}

void GeoTest::_convertDegreesToDMS_test()
{
    QCOMPARE(Geodesy::convertDegreesToDMS(m_origin.latitude(), true), QStringLiteral("47° 22' 35.04\" N"));
    QCOMPARE(Geodesy::convertDegreesToDMS(m_origin.longitude(), false), QStringLiteral("8° 32' 53.16\" E"));
    QCOMPARE(Geodesy::convertDegreesToDMS(-33.8568, true), QStringLiteral("33° 51' 24.48\" S"));
    QCOMPARE(Geodesy::convertDegreesToDMS(-151.2153, false), QStringLiteral("151° 12' 55.08\" W"));
    // Seconds that round up to 60 carry into minutes and degrees
    QCOMPARE(Geodesy::convertDegreesToDMS(9.9999999, true), QStringLiteral("10° 0' 0.00\" N"));
}

void GeoTest::_convertDMSToDegrees_test_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("isLatitude");
    QTest::addColumn<bool>("expectedOk");
    QTest::addColumn<double>("expected");

    const double lat = 47.0 + (22.0 / 60.0) + (35.04 / 3600.0);
    const double lon = 8.0 + (32.0 / 60.0) + (53.16 / 3600.0);

    QTest::newRow("dms symbols") << QStringLiteral("47°22'35.04\"N") << true << true << lat;
    QTest::newRow("dms typographic") << QStringLiteral("47° 22′ 35.04″ N") << true << true << lat;
    QTest::newRow("dms spaces") << QStringLiteral("47 22 35.04 N") << true << true << lat;
    QTest::newRow("dms leading hemisphere") << QStringLiteral("E 8 32 53.16") << false << true << lon;
    QTest::newRow("dms lowercase") << QStringLiteral("8 32 53.16 e") << false << true << lon;
    QTest::newRow("dms south") << QStringLiteral("47 22 35.04 S") << true << true << -lat;
    QTest::newRow("dms west") << QStringLiteral("W8 32 53.16") << false << true << -lon;
    QTest::newRow("dms negative") << QStringLiteral("-8 32 53.16") << false << true << -lon;
    QTest::newRow("ddm") << QStringLiteral("47 22.584 N") << true << true << lat;
    QTest::newRow("decimal") << QStringLiteral("47.3764") << true << true << 47.3764;
    QTest::newRow("decimal negative") << QStringLiteral("-8.5481") << false << true << -8.5481;
    QTest::newRow("negative zero degrees") << QStringLiteral("-0 30 0") << true << true << -0.5;
    QTest::newRow("latitude limit") << QStringLiteral("90 0 0 S") << true << true << -90.0;
    QTest::newRow("longitude limit") << QStringLiteral("180 W") << false << true << -180.0;

    QTest::newRow("empty") << QString() << true << false << 0.0;
    QTest::newRow("garbage") << QStringLiteral("abc") << true << false << 0.0;
    QTest::newRow("wrong axis letter") << QStringLiteral("47 22 35 E") << true << false << 0.0;
    QTest::newRow("minus with letter") << QStringLiteral("-47 22 35 N") << true << false << 0.0;
    QTest::newRow("minutes 60") << QStringLiteral("47 60 0 N") << true << false << 0.0;
    QTest::newRow("seconds 60") << QStringLiteral("47 22 60 N") << true << false << 0.0;
    QTest::newRow("latitude out of range") << QStringLiteral("91 N") << true << false << 0.0;
    QTest::newRow("longitude out of range") << QStringLiteral("180 0 1 E") << false << false << 0.0;
    QTest::newRow("too many fields") << QStringLiteral("47 22 35 1 N") << true << false << 0.0;
    QTest::newRow("fractional degrees") << QStringLiteral("47.5 22 N") << true << false << 0.0;
    QTest::newRow("fractional minutes") << QStringLiteral("47 22.5 35 N") << true << false << 0.0;
}

void GeoTest::_convertDMSToDegrees_test()
{
    QFETCH(QString, text);
    QFETCH(bool, isLatitude);
    QFETCH(bool, expectedOk);
    QFETCH(double, expected);

    bool ok = !expectedOk;
    const double result = Geodesy::convertDMSToDegrees(text, isLatitude, &ok);
    QCOMPARE(ok, expectedOk);
    QVERIFY2(qAbs(result - expected) <= 1e-9, qPrintable(QString::number(result, 'f', 10)));
}

void GeoTest::_convertDMSToGeo_test()
{
    QGeoCoordinate coord(0, 0, 123.0);
    QVERIFY(Geodesy::convertDMSToGeo(QStringLiteral("47 22 35.04 N"), QStringLiteral("8 32 53.16 E"), coord));
    QCOMPARE_FUZZY(coord.latitude(), m_origin.latitude(), 0.00001);
    QCOMPARE_FUZZY(coord.longitude(), m_origin.longitude(), 0.00001);
    QCOMPARE_FUZZY(coord.altitude(), 123.0, 0.00001);

    // A failed parse leaves the coordinate untouched
    const QGeoCoordinate before = coord;
    QVERIFY(!Geodesy::convertDMSToGeo(QStringLiteral("47 22 35.04 N"), QStringLiteral("8 32 53.16 N"), coord));
    QCOMPARE(coord, before);
}

void GeoTest::_dmsRoundTrip_test()
{
    // 0.01" of arc is ~0.3 m, so the round trip is exact to ~3e-6 degrees
    const QList<QGeoCoordinate> coords = {m_origin, QGeoCoordinate(-33.8568, 151.2153), QGeoCoordinate(0.0, 0.0), QGeoCoordinate(-89.99999, -179.99999)};
    for (const QGeoCoordinate& coord : coords) {
        QGeoCoordinate result;
        QVERIFY(Geodesy::convertDMSToGeo(Geodesy::convertDegreesToDMS(coord.latitude(), true), Geodesy::convertDegreesToDMS(coord.longitude(), false), result));
        QCOMPARE_FUZZY(result.latitude(), coord.latitude(), 3e-6);
        QCOMPARE_FUZZY(result.longitude(), coord.longitude(), 3e-6);
    }

    RC_QT_PROP("DMS formatting preserves coordinates to the displayed precision", [] {
        const double lat = *rc::qgc::latitude();
        const double lon = *rc::qgc::longitude();
        QGeoCoordinate result;
        RC_ASSERT(Geodesy::convertDMSToGeo(Geodesy::convertDegreesToDMS(lat, true), Geodesy::convertDegreesToDMS(lon, false), result));
        RC_ASSERT(qAbs(result.latitude() - lat) <= 3e-6);
        RC_ASSERT(qAbs(result.longitude() - lon) <= 3e-6);
    });
}

void GeoTest::_geodesicDistance_test()
{
    // Test distance from ETH Zurich to Eiffel Tower (Paris)
    const QGeoCoordinate zurich(47.3764, 8.5481, 0.0);
    const QGeoCoordinate paris(48.8584, 2.2945, 0.0);
    const double distance = Geodesy::geodesicDistance(zurich, paris);
    // Geodesic distance is approximately 493.7 km
    QCOMPARE_FUZZY(distance, 493739.0, 100.0);
    // Compare with Qt's spherical approximation to show difference
    const double qtDistance = zurich.distanceTo(paris);
    // Qt uses spherical model, should be slightly different
    QVERIFY(qAbs(distance - qtDistance) < 2000.0);  // Within 2km for this distance
}

void GeoTest::_polygonArea_test()
{
    // Fewer than 3 points
    QCOMPARE(Geodesy::polygonArea({}), 0.0);
    QCOMPARE(Geodesy::polygonArea({m_origin}), 0.0);
    QCOMPARE(Geodesy::polygonArea({m_origin, m_origin}), 0.0);
    // A square of 1 km by 1 km, whose area does not depend on its winding
    const QList<QGeoCoordinate> clockwise = {m_origin, {47.3853946, 8.5481}, {47.3853938, 8.5613437}, {47.3763992, 8.5613415}};
    const QList<QGeoCoordinate> counterClockwise(clockwise.crbegin(), clockwise.crend());
    QCOMPARE_FUZZY(Geodesy::polygonArea(clockwise), 1000000.0, 1000.0);
    QCOMPARE_FUZZY(Geodesy::polygonArea(counterClockwise), 1000000.0, 1000.0);
}

void GeoTest::_interpolatePath_test()
{
    // Test with same start and end
    const auto samePoints = Geodesy::interpolatePath(m_origin, m_origin, 5);
    QCOMPARE(samePoints.size(), 5);
    for (const auto& coord : samePoints) {
        QCOMPARE(coord, m_origin);
    }
    // Test with 2 points (minimum)
    const QGeoCoordinate dest(47.44, 8.64);
    const auto twoPoints = Geodesy::interpolatePath(m_origin, dest, 2);
    QCOMPARE(twoPoints.size(), 2);
    QVERIFY_COORDS_NEAR(twoPoints.first(), m_origin, 0.75);
    QVERIFY_COORDS_NEAR(twoPoints.last(), dest, 0.75);
    // Test with 11 points (10 segments of 1000m each)
    const QGeoCoordinate end(47.466345, 8.5481);  // 10 km north
    const auto elevenPoints = Geodesy::interpolatePath(m_origin, end, 11);
    QCOMPARE(elevenPoints.size(), 11);
    // Each segment should be approximately 1000m
    for (int i = 1; i < elevenPoints.size(); ++i) {
        const double segmentDist = Geodesy::geodesicDistance(elevenPoints[i - 1], elevenPoints[i]);
        QCOMPARE_FUZZY(segmentDist, 1000.0, 0.1);
    }
    // Test altitude interpolation
    const QGeoCoordinate startAlt(m_origin.latitude(), m_origin.longitude(), 100.0);
    const QGeoCoordinate endAlt(end.latitude(), end.longitude(), 200.0);
    const auto altPoints = Geodesy::interpolatePath(startAlt, endAlt, 11);
    QCOMPARE_FUZZY(altPoints[0].altitude(), 100.0, 0.01);
    QCOMPARE_FUZZY(altPoints[5].altitude(), 150.0, 0.01);
    QCOMPARE_FUZZY(altPoints[10].altitude(), 200.0, 0.01);
}

void GeoTest::_distanceProperties_test()
{
    RC_QT_PROP("distance is always non-negative", [] {
        const auto lat1 = *rc::qgc::latitude();
        const auto lon1 = *rc::qgc::longitude();
        const auto lat2 = *rc::qgc::latitude();
        const auto lon2 = *rc::qgc::longitude();

        const QGeoCoordinate c1(lat1, lon1);
        const QGeoCoordinate c2(lat2, lon2);

        const double distance = Geodesy::geodesicDistance(c1, c2);
        RC_ASSERT(distance >= 0.0);
    });

    RC_QT_PROP("distance is symmetric", [] {
        const auto lat1 = *rc::qgc::latitude();
        const auto lon1 = *rc::qgc::longitude();
        const auto lat2 = *rc::qgc::latitude();
        const auto lon2 = *rc::qgc::longitude();

        const QGeoCoordinate c1(lat1, lon1);
        const QGeoCoordinate c2(lat2, lon2);

        const double d1 = Geodesy::geodesicDistance(c1, c2);
        const double d2 = Geodesy::geodesicDistance(c2, c1);

        RC_ASSERT(qAbs(d1 - d2) < 0.001);
    });

    RC_QT_PROP("distance to self is zero", [] {
        const auto lat = *rc::qgc::latitude();
        const auto lon = *rc::qgc::longitude();

        const QGeoCoordinate c(lat, lon);
        const double distance = Geodesy::geodesicDistance(c, c);

        RC_ASSERT(qAbs(distance) < 0.001);
    });
}

void GeoTest::_nedRoundtripProperty_test()
{
    RC_QT_PROP("NED conversion roundtrips", [] {
        // Use origin near the test coordinate
        const QGeoCoordinate origin(47.0, 8.0, 0.0);

        // Generate coordinate close to origin (within ~10km)
        const auto latOffset = *rc::gen::inRange(-100, 100);
        const auto lonOffset = *rc::gen::inRange(-100, 100);
        const auto alt = *rc::gen::inRange(0, 1000);

        const double lat = origin.latitude() + (latOffset / 1000.0);
        const double lon = origin.longitude() + (lonOffset / 1000.0);
        const QGeoCoordinate original(lat, lon, alt);

        // Convert to NED
        double n = 0, e = 0, d = 0;
        Geodesy::convertGeoToNed(original, origin, n, e, d);

        // Convert back to Geo
        QGeoCoordinate result;
        Geodesy::convertNedToGeo(n, e, d, origin, result);

        // Should match within reasonable tolerance
        RC_ASSERT(result.isValid());
        RC_ASSERT(qAbs(result.latitude() - original.latitude()) < 0.0001);
        RC_ASSERT(qAbs(result.longitude() - original.longitude()) < 0.0001);
        RC_ASSERT(qAbs(result.altitude() - original.altitude()) < 0.1);
    });
}

void GeoTest::_benchmarkCoordinateConversions()
{
    const QGeoCoordinate coord(47.364869, 8.594398, 100.0);
    double n = 0, e = 0, d = 0;
    QGeoCoordinate result;

    auto bench = qgc::bench::ciConfig();
    bench.relative(true);

    bench.run("convertGeoToNed", [&] {
        Geodesy::convertGeoToNed(coord, m_origin, n, e, d);
        ankerl::nanobench::doNotOptimizeAway(n);
    });

    bench.run("convertNedToGeo", [&] {
        Geodesy::convertNedToGeo(n, e, d, m_origin, result);
        ankerl::nanobench::doNotOptimizeAway(result);
    });

    bench.run("geodesicDistance", [&] {
        const double dist = Geodesy::geodesicDistance(m_origin, coord);
        ankerl::nanobench::doNotOptimizeAway(dist);
    });
}

QGC_REGISTER_PORTABLE_TEST(GeoTest)
