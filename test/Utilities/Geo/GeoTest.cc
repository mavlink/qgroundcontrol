#include "GeoTest.h"

#include <QtCore/QtNumeric>
#include <QtGui/QVector3D>
#include <QtTest/QTest>

#include "Benchmarking.h"
#include "GeomagneticField.h"
#include "PropertyTesting.h"
#include "QGCGeo.h"
#include "UnitTestCoords.h"
#include "UnitTestMath.h"

static bool compareDoubles(double actual, double expected, double epsilon = 0.00001)
{
    return (qAbs(actual - expected) <= epsilon);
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

void GeoTest::_convertGeoToNed_test()
{
    const QGeoCoordinate coord(47.364869, 8.594398, 0.0);
    // Expected values from WGS84 ellipsoidal model (LocalCartesian)
    const double expectedX = -1280.954612;
    const double expectedY = 3497.196961;
    const double expectedZ = 1.085830;
    double x = 0., y = 0., z = 0.;
    QGCGeo::convertGeoToNed(coord, m_origin, x, y, z);
    // Use 0.01m tolerance (instead of default epsilon) because the WGS84 ellipsoidal
    // model and reference implementation can differ at the centimeter level due to
    // numerical precision and model approximations.
    QVERIFY(compareDoubles(x, expectedX, 0.01));
    QVERIFY(compareDoubles(y, expectedY, 0.01));
    QVERIFY(compareDoubles(z, expectedZ, 0.01));
}

void GeoTest::_convertGeoToNedAtOrigin_test()
{
    QGeoCoordinate coord(m_origin);
    coord.setAltitude(10.);  // offset altitude to test z
    const double expectedX = 0.;
    const double expectedY = 0.;
    const double expectedZ = -10.;
    double x = 0., y = 0., z = 0.;
    QGCGeo::convertGeoToNed(coord, m_origin, x, y, z);
    QVERIFY(compareDoubles(x, expectedX));
    QVERIFY(compareDoubles(y, expectedY));
    QVERIFY(compareDoubles(z, expectedZ));
}

void GeoTest::_convertNedToGeo_test()
{
    // Use values from WGS84 ellipsoidal model
    const double x = -1280.954612;
    const double y = 3497.196961;
    const double z = 1.085830;
    QGeoCoordinate coord(0, 0, 0);
    QGCGeo::convertNedToGeo(x, y, z, m_origin, coord);
    QVERIFY(coord.isValid());
    QVERIFY(compareDoubles(coord.latitude(), 47.364869, 0.00001));
    QVERIFY(compareDoubles(coord.longitude(), 8.594398, 0.00001));
    QVERIFY(compareDoubles(coord.altitude(), 0.0, 0.01));
}

void GeoTest::_convertNedToGeoAtOrigin_test()
{
    const double x = 0.0;
    const double y = 0.0;
    const double z = 0.0;
    QGeoCoordinate coord(0, 0, 0);
    QGCGeo::convertNedToGeo(x, y, z, m_origin, coord);
    QVERIFY(coord.isValid());
    QVERIFY(compareDoubles(coord.latitude(), m_origin.latitude()));
    QVERIFY(compareDoubles(coord.longitude(), m_origin.longitude()));
    QVERIFY(compareDoubles(coord.altitude(), m_origin.altitude()));
}

void GeoTest::_convertGeoToUTM_test()
{
    const QGeoCoordinate coord(m_origin);
    double easting = 0.;
    double northing = 0.;
    const int zone = QGCGeo::convertGeoToUTM(coord, easting, northing);
    QCOMPARE(zone, 32);
    QVERIFY(compareDoubles(easting, 465886.092246));
    QVERIFY(compareDoubles(northing, 5247092.44892));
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
    QCOMPARE(QGCGeo::convertGeoToUTM(QGeoCoordinate(latitude, longitude), easting, northing), 0);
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
    const bool result = QGCGeo::convertUTMToGeo(easting, northing, zone, southhemi, coord);
    QVERIFY(result);
    QVERIFY_COORDS_NEAR(coord, m_origin, 0.75);
    // The altitude is the caller's: the shapefile loader relies on a coordinate without one staying without one
    QCOMPARE(coord.altitude(), 123.5);
    QGeoCoordinate withoutAltitude;
    QVERIFY(QGCGeo::convertUTMToGeo(easting, northing, zone, southhemi, withoutAltitude));
    QCOMPARE(withoutAltitude.type(), QGeoCoordinate::Coordinate2D);

    // GeographicLib gives NaN for these instead of throwing
    const QGeoCoordinate original(1.0, 2.0, 3.0);
    QGeoCoordinate unchanged(original);
    QVERIFY(!QGCGeo::convertUTMToGeo(qQNaN(), northing, zone, southhemi, unchanged));
    QVERIFY(!QGCGeo::convertUTMToGeo(easting, qQNaN(), zone, southhemi, unchanged));
    QCOMPARE(unchanged, original);
}

void GeoTest::_convertGeoToMGRS_test()
{
    const QGeoCoordinate coord(m_origin);
    const QString result = QGCGeo::convertGeoToMGRS(coord);
    QCOMPARE(result, "32TMT 65886 47092");
}

void GeoTest::_convertMGRSToGeo_test()
{
    const QString mgrs("32T MT 65886 47092");
    QGeoCoordinate coord(0, 0, 123.5);
    const bool result = QGCGeo::convertMGRSToGeo(mgrs, coord);
    QVERIFY(result);
    QVERIFY_COORDS_NEAR(coord, m_origin, 0.75);
    QCOMPARE(coord.altitude(), 123.5);
    QGeoCoordinate withoutAltitude;
    QVERIFY(QGCGeo::convertMGRSToGeo(mgrs, withoutAltitude));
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
    QVERIFY(!QGCGeo::convertMGRSToGeo(mgrs, coord));
    QCOMPARE(coord, original);
}

void GeoTest::_convertDegreesToDMS_test()
{
    QCOMPARE(QGCGeo::convertDegreesToDMS(m_origin.latitude(), true), QStringLiteral("47° 22' 35.04\" N"));
    QCOMPARE(QGCGeo::convertDegreesToDMS(m_origin.longitude(), false), QStringLiteral("8° 32' 53.16\" E"));
    QCOMPARE(QGCGeo::convertDegreesToDMS(-33.8568, true), QStringLiteral("33° 51' 24.48\" S"));
    QCOMPARE(QGCGeo::convertDegreesToDMS(-151.2153, false), QStringLiteral("151° 12' 55.08\" W"));
    // Seconds that round up to 60 carry into minutes and degrees
    QCOMPARE(QGCGeo::convertDegreesToDMS(9.9999999, true), QStringLiteral("10° 0' 0.00\" N"));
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
    const double result = QGCGeo::convertDMSToDegrees(text, isLatitude, &ok);
    QCOMPARE(ok, expectedOk);
    QVERIFY2(compareDoubles(result, expected, 1e-9), qPrintable(QString::number(result, 'f', 10)));
}

void GeoTest::_convertDMSToGeo_test()
{
    QGeoCoordinate coord(0, 0, 123.0);
    QVERIFY(QGCGeo::convertDMSToGeo(QStringLiteral("47 22 35.04 N"), QStringLiteral("8 32 53.16 E"), coord));
    QVERIFY(compareDoubles(coord.latitude(), m_origin.latitude()));
    QVERIFY(compareDoubles(coord.longitude(), m_origin.longitude()));
    QVERIFY(compareDoubles(coord.altitude(), 123.0));

    // A failed parse leaves the coordinate untouched
    const QGeoCoordinate before = coord;
    QVERIFY(!QGCGeo::convertDMSToGeo(QStringLiteral("47 22 35.04 N"), QStringLiteral("8 32 53.16 N"), coord));
    QCOMPARE(coord, before);
}

void GeoTest::_dmsRoundTrip_test()
{
    // 0.01" of arc is ~0.3 m, so the round trip is exact to ~3e-6 degrees
    const QList<QGeoCoordinate> coords = {m_origin, QGeoCoordinate(-33.8568, 151.2153), QGeoCoordinate(0.0, 0.0), QGeoCoordinate(-89.99999, -179.99999)};
    for (const QGeoCoordinate& coord : coords) {
        QGeoCoordinate result;
        QVERIFY(QGCGeo::convertDMSToGeo(QGCGeo::convertDegreesToDMS(coord.latitude(), true), QGCGeo::convertDegreesToDMS(coord.longitude(), false), result));
        QVERIFY(compareDoubles(result.latitude(), coord.latitude(), 3e-6));
        QVERIFY(compareDoubles(result.longitude(), coord.longitude(), 3e-6));
    }
}

void GeoTest::_convertGeodeticToEcef_test()
{
    const QGeoCoordinate coord(m_origin.latitude(), m_origin.longitude(), 100.0);
    const QVector3D ecef = QGCGeo::convertGeodeticToEcef(coord);
    // ECEF coordinates for ETH campus at 100m altitude
    QVERIFY(compareDoubles(ecef.x(), 4278990.18, 1.0));
    QVERIFY(compareDoubles(ecef.y(), 643172.29, 1.0));
    QVERIFY(compareDoubles(ecef.z(), 4670276.60, 1.0));
}

void GeoTest::_convertEcefToGeodetic_test()
{
    const QVector3D ecef(4278990.18f, 643172.29f, 4670276.60f);
    const QGeoCoordinate coord = QGCGeo::convertEcefToGeodetic(ecef);
    QVERIFY(coord.isValid());
    QVERIFY(compareDoubles(coord.latitude(), m_origin.latitude(), 0.0001));
    QVERIFY(compareDoubles(coord.longitude(), m_origin.longitude(), 0.0001));
    QVERIFY(compareDoubles(coord.altitude(), 100.0, 1.0));
}

void GeoTest::_convertGpsToEnu_test()
{
    const QGeoCoordinate coord(47.364869, 8.594398, 50.0);
    const QVector3D enu = QGCGeo::convertGpsToEnu(coord, m_origin);
    // ENU: East, North, Up (WGS84 ellipsoidal)
    QVERIFY(compareDoubles(enu.x(), 3497.22, 1.0));   // East
    QVERIFY(compareDoubles(enu.y(), -1280.96, 1.0));  // North
    QVERIFY(compareDoubles(enu.z(), 48.91, 0.1));     // Up (ellipsoidal height)
}

void GeoTest::_convertEnuToGps_test()
{
    const QVector3D enu(3497.22f, -1280.96f, 48.91f);
    const QGeoCoordinate coord = QGCGeo::convertEnuToGps(enu, m_origin);
    QVERIFY(coord.isValid());
    QVERIFY(compareDoubles(coord.latitude(), 47.364869, 0.0001));
    QVERIFY(compareDoubles(coord.longitude(), 8.594398, 0.0001));
    QVERIFY(compareDoubles(coord.altitude(), 50.0, 0.2));
}

void GeoTest::_convertEcefToEnu_test()
{
    // Convert a known geodetic point to ECEF first
    const QGeoCoordinate coord(47.364869, 8.594398, 50.0);
    const QVector3D ecef = QGCGeo::convertGeodeticToEcef(coord);
    // Then convert ECEF to ENU relative to origin
    const QVector3D enu = QGCGeo::convertEcefToEnu(ecef, m_origin);
    // Note: QVector3D uses float, so ECEF round-trips have reduced precision
    QVERIFY(compareDoubles(enu.x(), 3497.22, 2.0));   // East
    QVERIFY(compareDoubles(enu.y(), -1280.96, 2.0));  // North
    QVERIFY(compareDoubles(enu.z(), 48.91, 1.0));     // Up
}

void GeoTest::_convertEnuToEcef_test()
{
    const QVector3D enu(3497.22f, -1280.96f, 48.91f);
    const QVector3D ecef = QGCGeo::convertEnuToEcef(enu, m_origin);
    // Convert back to geodetic to verify
    // Note: QVector3D uses float, so ECEF round-trips have reduced precision
    const QGeoCoordinate coord = QGCGeo::convertEcefToGeodetic(ecef);
    QVERIFY(coord.isValid());
    QVERIFY(compareDoubles(coord.latitude(), 47.364869, 0.001));
    QVERIFY(compareDoubles(coord.longitude(), 8.594398, 0.001));
    QVERIFY(compareDoubles(coord.altitude(), 50.0, 1.0));
}

void GeoTest::_geodesicDistance_test()
{
    // Test distance from ETH Zurich to Eiffel Tower (Paris)
    const QGeoCoordinate zurich(47.3764, 8.5481, 0.0);
    const QGeoCoordinate paris(48.8584, 2.2945, 0.0);
    const double distance = QGCGeo::geodesicDistance(zurich, paris);
    // Geodesic distance is approximately 493.7 km
    QVERIFY(compareDoubles(distance, 493739.0, 100.0));
    // Compare with Qt's spherical approximation to show difference
    const double qtDistance = zurich.distanceTo(paris);
    // Qt uses spherical model, should be slightly different
    QVERIFY(qAbs(distance - qtDistance) < 2000.0);  // Within 2km for this distance
}

void GeoTest::_geodesicAzimuth_test()
{
    // Test azimuth from ETH Zurich heading northwest to Paris
    const QGeoCoordinate zurich(47.3764, 8.5481, 0.0);
    const QGeoCoordinate paris(48.8584, 2.2945, 0.0);
    const double azimuth = QGCGeo::geodesicAzimuth(zurich, paris);
    // Azimuth is approximately 291.8 degrees (northwest)
    QVERIFY(compareDoubles(azimuth, 291.8, 1.0));
    // Test due north
    const QGeoCoordinate north(48.3764, 8.5481, 0.0);
    const double northAzimuth = QGCGeo::geodesicAzimuth(zurich, north);
    QVERIFY(compareDoubles(northAzimuth, 0.0, 0.1));
    // Test due east
    const QGeoCoordinate east(47.3764, 9.5481, 0.0);
    const double eastAzimuth = QGCGeo::geodesicAzimuth(zurich, east);
    QVERIFY(compareDoubles(eastAzimuth, 90.0, 1.0));
}

void GeoTest::_geodesicDestination_test()
{
    const QGeoCoordinate start(47.3764, 8.5481, 100.0);
    // Go 1000m north
    const QGeoCoordinate northDest = QGCGeo::geodesicDestination(start, 0.0, 1000.0);
    QVERIFY(northDest.isValid());
    QVERIFY(northDest.latitude() > start.latitude());
    QVERIFY(compareDoubles(northDest.longitude(), start.longitude(), 0.0001));
    QVERIFY(compareDoubles(northDest.altitude(), start.altitude(), 0.01));
    // Go 1000m east
    const QGeoCoordinate eastDest = QGCGeo::geodesicDestination(start, 90.0, 1000.0);
    QVERIFY(eastDest.isValid());
    QVERIFY(compareDoubles(eastDest.latitude(), start.latitude(), 0.001));
    QVERIFY(eastDest.longitude() > start.longitude());
}

void GeoTest::_geodesicRoundTrip_test()
{
    // Verify that destination + inverse gives back original distance/azimuth
    const QGeoCoordinate start(47.3764, 8.5481, 0.0);
    const double originalAzimuth = 45.0;
    const double originalDistance = 5000.0;
    // Calculate destination
    const QGeoCoordinate dest = QGCGeo::geodesicDestination(start, originalAzimuth, originalDistance);
    // Calculate distance and azimuth back
    const double calculatedDistance = QGCGeo::geodesicDistance(start, dest);
    const double calculatedAzimuth = QGCGeo::geodesicAzimuth(start, dest);
    QVERIFY(compareDoubles(calculatedDistance, originalDistance, 0.01));
    QVERIFY(compareDoubles(calculatedAzimuth, originalAzimuth, 0.0001));
}

void GeoTest::_pathLength_test()
{
    // Empty and single-point paths
    QCOMPARE(QGCGeo::pathLength({}), 0.0);
    QCOMPARE(QGCGeo::pathLength({m_origin}), 0.0);
    // Simple path: origin -> 1km north -> 1km east
    const QGeoCoordinate north = QGCGeo::geodesicDestination(m_origin, 0.0, 1000.0);
    const QGeoCoordinate northEast = QGCGeo::geodesicDestination(north, 90.0, 1000.0);
    const QList<QGeoCoordinate> path = {m_origin, north, northEast};
    const double length = QGCGeo::pathLength(path);
    // Should be approximately 2000m
    QVERIFY(compareDoubles(length, 2000.0, 1.0));
}

void GeoTest::_polygonArea_test()
{
    // Fewer than 3 points
    QCOMPARE(QGCGeo::polygonArea({}), 0.0);
    QCOMPARE(QGCGeo::polygonArea({m_origin}), 0.0);
    QCOMPARE(QGCGeo::polygonArea({m_origin, m_origin}), 0.0);
    // Create a roughly 1km x 1km square
    const QGeoCoordinate sw = m_origin;
    const QGeoCoordinate nw = QGCGeo::geodesicDestination(sw, 0.0, 1000.0);
    const QGeoCoordinate ne = QGCGeo::geodesicDestination(nw, 90.0, 1000.0);
    const QGeoCoordinate se = QGCGeo::geodesicDestination(sw, 90.0, 1000.0);
    const QList<QGeoCoordinate> square = {sw, nw, ne, se};
    const double area = QGCGeo::polygonArea(square);
    // Should be approximately 1,000,000 m² (1 km²)
    QVERIFY(compareDoubles(area, 1000000.0, 1000.0));  // Within 0.1%
}

void GeoTest::_polygonPerimeter_test()
{
    // Fewer than 2 points
    QCOMPARE(QGCGeo::polygonPerimeter({}), 0.0);
    QCOMPARE(QGCGeo::polygonPerimeter({m_origin}), 0.0);
    // Create a roughly 1km x 1km square
    const QGeoCoordinate sw = m_origin;
    const QGeoCoordinate nw = QGCGeo::geodesicDestination(sw, 0.0, 1000.0);
    const QGeoCoordinate ne = QGCGeo::geodesicDestination(nw, 90.0, 1000.0);
    const QGeoCoordinate se = QGCGeo::geodesicDestination(sw, 90.0, 1000.0);
    const QList<QGeoCoordinate> square = {sw, nw, ne, se};
    const double perimeter = QGCGeo::polygonPerimeter(square);
    // Should be approximately 4000m
    QVERIFY(compareDoubles(perimeter, 4000.0, 1.0));
}

void GeoTest::_interpolatePath_test()
{
    // Test with same start and end
    const auto samePoints = QGCGeo::interpolatePath(m_origin, m_origin, 5);
    QCOMPARE(samePoints.size(), 5);
    for (const auto& coord : samePoints) {
        QCOMPARE(coord, m_origin);
    }
    // Test with 2 points (minimum)
    const QGeoCoordinate dest = QGCGeo::geodesicDestination(m_origin, 45.0, 10000.0);
    const auto twoPoints = QGCGeo::interpolatePath(m_origin, dest, 2);
    QCOMPARE(twoPoints.size(), 2);
    QVERIFY(compareDoubles(twoPoints.first().latitude(), m_origin.latitude()));
    QVERIFY(compareDoubles(twoPoints.first().longitude(), m_origin.longitude()));
    QVERIFY(compareDoubles(twoPoints.last().latitude(), dest.latitude()));
    QVERIFY(compareDoubles(twoPoints.last().longitude(), dest.longitude()));
    // Test with 11 points (10 segments of 1000m each)
    const QGeoCoordinate end = QGCGeo::geodesicDestination(m_origin, 0.0, 10000.0);
    const auto elevenPoints = QGCGeo::interpolatePath(m_origin, end, 11);
    QCOMPARE(elevenPoints.size(), 11);
    // Each segment should be approximately 1000m
    for (int i = 1; i < elevenPoints.size(); ++i) {
        const double segmentDist = QGCGeo::geodesicDistance(elevenPoints[i - 1], elevenPoints[i]);
        QVERIFY(compareDoubles(segmentDist, 1000.0, 0.1));
    }
    // Total path length should be 10000m
    const double totalLen = QGCGeo::pathLength(elevenPoints);
    QVERIFY(compareDoubles(totalLen, 10000.0, 0.1));
    // Test altitude interpolation
    const QGeoCoordinate startAlt(m_origin.latitude(), m_origin.longitude(), 100.0);
    const QGeoCoordinate endAlt(end.latitude(), end.longitude(), 200.0);
    const auto altPoints = QGCGeo::interpolatePath(startAlt, endAlt, 11);
    QVERIFY(compareDoubles(altPoints[0].altitude(), 100.0, 0.01));
    QVERIFY(compareDoubles(altPoints[5].altitude(), 150.0, 0.01));
    QVERIFY(compareDoubles(altPoints[10].altitude(), 200.0, 0.01));
}

void GeoTest::_interpolateAtDistance_test()
{
    // Test at distance 0
    const QGeoCoordinate dest = QGCGeo::geodesicDestination(m_origin, 0.0, 5000.0);
    const auto atZero = QGCGeo::interpolateAtDistance(m_origin, dest, 0.0);
    QVERIFY(compareDoubles(atZero.latitude(), m_origin.latitude()));
    QVERIFY(compareDoubles(atZero.longitude(), m_origin.longitude()));
    // Test at distance beyond end (should clamp to end)
    const auto beyondEnd = QGCGeo::interpolateAtDistance(m_origin, dest, 10000.0);
    QVERIFY(compareDoubles(beyondEnd.latitude(), dest.latitude()));
    QVERIFY(compareDoubles(beyondEnd.longitude(), dest.longitude()));
    // Test midpoint
    const auto midpoint = QGCGeo::interpolateAtDistance(m_origin, dest, 2500.0);
    const double distToMid = QGCGeo::geodesicDistance(m_origin, midpoint);
    const double distFromMid = QGCGeo::geodesicDistance(midpoint, dest);
    QVERIFY(compareDoubles(distToMid, 2500.0, 0.1));
    QVERIFY(compareDoubles(distFromMid, 2500.0, 0.1));
    // Test altitude interpolation at midpoint
    const QGeoCoordinate startAlt(m_origin.latitude(), m_origin.longitude(), 0.0);
    const QGeoCoordinate endAlt(dest.latitude(), dest.longitude(), 100.0);
    const auto midAlt = QGCGeo::interpolateAtDistance(startAlt, endAlt, 2500.0);
    QVERIFY(compareDoubles(midAlt.altitude(), 50.0, 0.1));
    // Test same start and end
    const auto same = QGCGeo::interpolateAtDistance(m_origin, m_origin, 100.0);
    QCOMPARE(same, m_origin);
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

        const double distance = QGCGeo::geodesicDistance(c1, c2);
        RC_ASSERT(distance >= 0.0);
    });

    RC_QT_PROP("distance is symmetric", [] {
        const auto lat1 = *rc::qgc::latitude();
        const auto lon1 = *rc::qgc::longitude();
        const auto lat2 = *rc::qgc::latitude();
        const auto lon2 = *rc::qgc::longitude();

        const QGeoCoordinate c1(lat1, lon1);
        const QGeoCoordinate c2(lat2, lon2);

        const double d1 = QGCGeo::geodesicDistance(c1, c2);
        const double d2 = QGCGeo::geodesicDistance(c2, c1);

        RC_ASSERT(qAbs(d1 - d2) < 0.001);
    });

    RC_QT_PROP("distance to self is zero", [] {
        const auto lat = *rc::qgc::latitude();
        const auto lon = *rc::qgc::longitude();

        const QGeoCoordinate c(lat, lon);
        const double distance = QGCGeo::geodesicDistance(c, c);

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
        QGCGeo::convertGeoToNed(original, origin, n, e, d);

        // Convert back to Geo
        QGeoCoordinate result;
        QGCGeo::convertNedToGeo(n, e, d, origin, result);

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
        QGCGeo::convertGeoToNed(coord, m_origin, n, e, d);
        ankerl::nanobench::doNotOptimizeAway(n);
    });

    bench.run("convertNedToGeo", [&] {
        QGCGeo::convertNedToGeo(n, e, d, m_origin, result);
        ankerl::nanobench::doNotOptimizeAway(result);
    });

    bench.run("geodesicDistance", [&] {
        const double dist = QGCGeo::geodesicDistance(m_origin, coord);
        ankerl::nanobench::doNotOptimizeAway(dist);
    });

    bench.run("geodesicAzimuth", [&] {
        const double az = QGCGeo::geodesicAzimuth(m_origin, coord);
        ankerl::nanobench::doNotOptimizeAway(az);
    });

    bench.run("geodesicDestination", [&] {
        const auto dest = QGCGeo::geodesicDestination(m_origin, 45.0, 1000.0);
        ankerl::nanobench::doNotOptimizeAway(dest);
    });
}

QGC_REGISTER_PORTABLE_TEST(GeoTest)
