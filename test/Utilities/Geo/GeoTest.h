#pragma once

#include <QtPositioning/QGeoCoordinate>

#include "PortableTest.h"

class GeoTest : public PortableTest
{
    Q_OBJECT

private slots:
    void _geomagneticField_data();
    void _geomagneticField();
    void _magneticDisturbance_data();
    void _magneticDisturbance();
    void _convertGeoToNed_test();
    void _convertGeoToNedAtOrigin_test();
    void _convertNedToGeo_test();
    void _convertNedToGeoAtOrigin_test();

    void _convertGeoToUTM_test();
    void _convertUTMToGeo_test();
    void _convertGeoToMGRS_test();
    void _convertMGRSToGeo_test();
    UT_PARAMETERIZED_TEST(_convertMGRSToGeoInvalid_test);

    void _convertDegreesToDMS_test();
    void _convertDMSToDegrees_test_data();
    void _convertDMSToDegrees_test();
    void _convertDMSToGeo_test();
    void _dmsRoundTrip_test();

    void _convertGeodeticToEcef_test();
    void _convertEcefToGeodetic_test();
    void _convertGpsToEnu_test();
    void _convertEnuToGps_test();
    void _convertEcefToEnu_test();
    void _convertEnuToEcef_test();

    void _geodesicDistance_test();
    void _geodesicAzimuth_test();
    void _geodesicDestination_test();
    void _geodesicRoundTrip_test();

    void _pathLength_test();
    void _polygonArea_test();
    void _polygonPerimeter_test();

    void _interpolatePath_test();
    void _interpolateAtDistance_test();

    // Property-based tests
    void _distanceProperties_test();
    void _nedRoundtripProperty_test();

    // Benchmarks (nanobench)
    void _benchmarkCoordinateConversions();

    // Benchmarks (QBENCHMARK)
    void _qbenchmarkGeodesicDistance();

private:
    /// Use ETH campus (47.3764° N, 8.5481° E)
    const QGeoCoordinate m_origin{47.3764, 8.5481, 0.0};
};
