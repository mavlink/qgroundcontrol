#pragma once

#include <optional>

class QGeoCoordinate;

/// The height of the geoid, or mean sea level, above the WGS84 ellipsoid in meters, from the EGM96 model. Add it to a
/// height above mean sea level for a height above the ellipsoid. Within about a meter, so not for surveying. Empty for an
/// invalid coordinate. Can be called from any thread.
[[nodiscard]] std::optional<double> geoidHeight(const QGeoCoordinate& coordinate);
