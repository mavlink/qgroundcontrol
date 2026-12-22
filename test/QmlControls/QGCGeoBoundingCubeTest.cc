#include "QGCGeoBoundingCubeTest.h"

#include <algorithm>
#include <cmath>

#include <QtCore/QList>
#include <QtPositioning/QGeoCoordinate>

#include "QGCGeoBoundingCube.h"

void QGCGeoBoundingCubeTest::_aroundIsNarrowestLongitudeRange_data()
{
    QTest::addColumn<QList<double>>("longitudes");
    QTest::addColumn<double>("west");
    QTest::addColumn<double>("east");

    QTest::newRow("oneCoordinate") << QList<double>{12.5} << 12.5 << 12.5;
    QTest::newRow("awayFromAntimeridian") << QList<double>{8.5, -3.0, 20.0} << -3.0 << 20.0;
    // mavlink/qgroundcontrol#15551: the corners are the outermost coordinates, not the two nearest the line
    QTest::newRow("acrossAntimeridian") << QList<double>{179.98, 179.99, -179.99, -179.98} << 179.98 << -179.98;
    QTest::newRow("eastEdgeOnAntimeridian") << QList<double>{179.0, -180.0} << 179.0 << -180.0;
    QTest::newRow("westEdgeOnAntimeridian") << QList<double>{180.0, -179.0} << 180.0 << -179.0;
    QTest::newRow("oneCoordinateOnAntimeridian") << QList<double>{180.0} << 180.0 << 180.0;
    QTest::newRow("onlyOnAntimeridian") << QList<double>{180.0, -180.0} << 180.0 << -180.0;
}

void QGCGeoBoundingCubeTest::_aroundIsNarrowestLongitudeRange()
{
    QFETCH(QList<double>, longitudes);
    QFETCH(double, west);
    QFETCH(double, east);

    QList<QGeoCoordinate> coordinates;
    for (int i = 0; i < longitudes.count(); i++) {
        coordinates.append(QGeoCoordinate(-17.0 + i, longitudes[i], 10.0 * (i + 1)));
    }
    const QGCGeoBoundingCube cube = QGCGeoBoundingCube::around(coordinates);

    QVERIFY(cube.isValid());
    QCOMPARE(cube.pointNW.longitude(), west);
    QCOMPARE(cube.pointSE.longitude(), east);
    QCOMPARE(cube.pointNW.latitude(), -17.0 + (longitudes.count() - 1));
    QCOMPARE(cube.pointSE.latitude(), -17.0);
    QCOMPARE(cube.pointNW.altitude(), 10.0);
    QCOMPARE(cube.pointSE.altitude(), 10.0 * longitudes.count());
}

void QGCGeoBoundingCubeTest::_aroundNoValidCoordinatesIsNotValid()
{
    QVERIFY(!QGCGeoBoundingCube::around({}).isValid());
    QVERIFY(!QGCGeoBoundingCube::around({QGeoCoordinate()}).isValid());
}

void QGCGeoBoundingCubeTest::_centerIsMidwayAlongTheCube_data()
{
    QTest::addColumn<double>("west");
    QTest::addColumn<double>("east");
    QTest::addColumn<double>("center");

    QTest::newRow("awayFromAntimeridian") << -3.0 << 20.0 << 8.5;
    QTest::newRow("acrossAntimeridian") << 179.98 << -179.98 << 180.0;
    QTest::newRow("mostlyWestOfAntimeridian") << 170.0 << -178.0 << 176.0;
    QTest::newRow("mostlyEastOfAntimeridian") << 178.0 << -170.0 << -176.0;
    QTest::newRow("noWidthOnAntimeridian") << 180.0 << -180.0 << 180.0;
}

void QGCGeoBoundingCubeTest::_centerIsMidwayAlongTheCube()
{
    QFETCH(double, west);
    QFETCH(double, east);
    QFETCH(double, center);

    const QGCGeoBoundingCube cube(QGeoCoordinate(12.0, west, 10.0), QGeoCoordinate(10.0, east, 30.0));
    const QGeoCoordinate actual = cube.center();

    QCOMPARE(actual.latitude(), 11.0);
    QCOMPARE(actual.altitude(), 20.0);
    // 180 and -180 are the same meridian
    double offCenter = std::abs(actual.longitude() - center);
    offCenter = std::min(offCenter, 360.0 - offCenter);
    QVERIFY2(offCenter < 1e-9, qPrintable(QStringLiteral("center at %1").arg(actual.longitude())));
}

UT_REGISTER_TEST_LIGHTWEIGHT(QGCGeoBoundingCubeTest, TestLabel::Unit)
