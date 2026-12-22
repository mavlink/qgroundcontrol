#pragma once

#include <QtPositioning/QGeoCoordinate>

#include "GPSReceiverConfig.h"

/// @a position for display. Its altitude stays the WGS84 ellipsoid height, although Qt documents altitudes as above
/// sea level.
[[nodiscard]] inline QGeoCoordinate gpsEllipsoidCoordinate(const GPSEllipsoidPosition& position)
{
    return {position.latitudeDegrees, position.longitudeDegrees, position.altitudeMeters};
}
