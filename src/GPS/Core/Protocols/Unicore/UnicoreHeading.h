#pragma once

#include <array>
#include <cmath>
#include <optional>
#include <string_view>

#include "GPSASCIILog.h"
#include "NMEASentence.h"

namespace Unicore {

struct Heading
{
    /// NaN without fixed ambiguities.
    double degrees = NAN;
    double accuracyDegrees = NAN;
};

/// The heading in a UNIHEADINGA log, "...;<solution status>,<type>,<length>,<heading>,<pitch>,<reserved>,<heading
/// deviation>,..."; nullopt for any other line.
[[nodiscard]] inline std::optional<Heading> heading(std::string_view line)
{
    constexpr size_t STATUS = 0;
    constexpr size_t TYPE = 1;
    constexpr size_t HEADING = 3;
    constexpr size_t DEVIATION = 6;
    constexpr size_t MAX_FIELDS = 24;
    const auto log = gpsASCIILog(line);
    if (!log || log->name != "UNIHEADINGA") {
        return std::nullopt;
    }
    const size_t body = line.find(';') + 1;
    std::array<std::string_view, MAX_FIELDS> fields{};
    if (NMEA::splitFields(line.substr(body, line.rfind('*') - body), fields) <= DEVIATION) {
        return std::nullopt;
    }
    Heading result;
    // L1_INT, WIDE_INT and NARROW_INT are the types with fixed ambiguities.
    if (fields[STATUS] != "SOL_COMPUTED" || !fields[TYPE].ends_with("_INT")) {
        return result;
    }
    const auto degrees = NMEA::number<double>(fields[HEADING]);
    if (degrees && *degrees >= 0 && *degrees <= 360) {
        result.degrees = *degrees;
        if (const auto deviation = NMEA::number<double>(fields[DEVIATION]); deviation && *deviation > 0) {
            result.accuracyDegrees = *deviation;
        }
    }
    return result;
}

}  // namespace Unicore
