#pragma once

#include <cmath>
#include <cstdint>

namespace CoordinateUnits {

/// Degrees of a coordinate in 1e-7 degree units, as u-blox and MAVLink send them. Dividing gives the nearest double;
/// multiplying by 1e-7 does not, and truncating the result to send it back is then more often one unit off.
[[nodiscard]] constexpr double degreesFromE7(int32_t value)
{
    return value / 1e7;
}

/// Some MAVLink command and mission fields truncate toward zero.
[[nodiscard]] constexpr int32_t truncatedDegreesToE7(double degrees)
{
    return static_cast<int32_t>(degrees * 1e7);
}

/// The nearest value in 1e-7 degree units for a valid latitude or longitude.
[[nodiscard]] inline int32_t degreesToE7(double degrees)
{
    return static_cast<int32_t>(std::llround(degrees * 1e7));
}

[[nodiscard]] constexpr double metersFromMillimeters(int32_t value)
{
    return value / 1000.0;
}

/// @a meters rounded to whole millimetres.
[[nodiscard]] inline double roundedToMillimeters(double meters)
{
    return static_cast<double>(std::llround(meters * 1000.0)) / 1000.0;
}

}  // namespace CoordinateUnits
