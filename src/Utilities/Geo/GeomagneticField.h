#pragma once

#include <limits>
#include <optional>

class QDateTime;
class QGeoCoordinate;

/// A magnetic field relative to gravity, in nanotesla. NaN when it is unknown.
struct MagneticFieldStrength
{
    double horizontal = std::numeric_limits<double>::quiet_NaN();
    double down = std::numeric_limits<double>::quiet_NaN();
};

/// The Earth's magnetic field at a place and time.
struct GeomagneticField
{
    /// Degrees to add to a magnetic heading for a true heading.
    double declination = 0;
    MagneticFieldStrength strength;

    /// Whether @a measured is close enough to this field to trust a compass. A sensor that is out of calibration or
    /// near metal can report the wrong direction while the platform rates it as fully calibrated.
    [[nodiscard]] bool matches(const MagneticFieldStrength& measured) const;
};

/// The field at sea level from the World Magnetic Model. Empty near the magnetic poles, where a compass is unusable,
/// and for an invalid coordinate.
[[nodiscard]] std::optional<GeomagneticField> geomagneticField(const QGeoCoordinate& coordinate, const QDateTime& time);
