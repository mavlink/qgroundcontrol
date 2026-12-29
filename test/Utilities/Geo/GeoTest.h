#pragma once

#include <QtPositioning/QGeoCoordinate>

#include "PortableTest.h"

class GeoTest : public PortableTest
{
    Q_OBJECT

private slots:
    void _degreesE7_data();
    void _degreesE7();
    void _coordinateRounding();
    void _geomagneticField_data();
    void _geomagneticField();
    void _magneticDisturbance_data();
    void _magneticDisturbance();
    UT_PARAMETERIZED_TEST(_geoidHeight_test);
    void _convertGeoToNed_test();
    void _convertGeoToNedAtOrigin_test();
    void _convertNedToGeo_test();
    void _convertNedToGeoAtOrigin_test();

    void _convertGeoToUTM_test();
    UT_PARAMETERIZED_TEST(_convertGeoToUTMOutsideUTM_test);
    void _convertUTMToGeo_test();
    void _convertGeoToMGRS_test();
    void _convertMGRSToGeo_test();
    UT_PARAMETERIZED_TEST(_convertMGRSToGeoInvalid_test);

    void _convertDegreesToDMS_test();
    UT_PARAMETERIZED_TEST(_convertDMSToDegrees_test);
    void _convertDMSToGeo_test();
    void _dmsRoundTrip_test();

    void _convertGpsToEnu_test();

    void _geodesicDistance_test();

    void _polygonArea_test();

    void _interpolatePath_test();

    // Property-based tests
    void _distanceProperties_test();
    void _nedRoundtripProperty_test();

    // Benchmarks (nanobench)
    void _benchmarkCoordinateConversions();

private:
    /// Use ETH campus (47.3764° N, 8.5481° E)
    const QGeoCoordinate m_origin{47.3764, 8.5481, 0.0};
};
