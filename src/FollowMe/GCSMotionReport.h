#pragma once

struct GCSMotionReport
{
    int lat_int;            // Latitude in 1e-7 degrees
    int lon_int;            // Longitude in 1e-7 degrees
    double altMetersAMSL;   // Ground station or fallback home altitude above mean sea level, in meters
    double headingDegrees;  // Antenna heading or course over ground, retained while stopped, or NaN
    double vxMetersPerSec;  // X velocity in NED frame in meter / s
    double vyMetersPerSec;  // Y velocity in NED frame in meter / s
    double vzMetersPerSec;  // Z velocity in NED frame in meter / s, zero unless altMetersAMSL is the ground station's
    double pos_std_dev[3];
};
