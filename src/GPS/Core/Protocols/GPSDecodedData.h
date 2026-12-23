#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>

#include "GPSProtocolEvent.h"
#include "GPSReceiverReports.h"

/// How GPSDriver adapts decoded events to public reports.
namespace GPSDecodedData {

GPSPositionReport position(const GPSDecodedPosition& source, const GPSIntegrityReport& diagnostic, uint64_t nowUs = 0, const GPSHeadingReport& heading = {});

/// The satellite counts GPSDriver reports. A full snapshot replaces all constellations. A delta updates only the
/// counts it carries, never with an older receipt. Each constellation prefers its own fresh view and usage over
/// combined NMEA reports, independently for each count. A fresh receiver count stands in for an incomplete sum.
class SatelliteCounts
{
public:
    // Leave time for a 5–6 second GSV cycle and multipart assembly. Position freshness is independent.
    static constexpr std::chrono::milliseconds FRESHNESS_TIMEOUT{10000};

    GPSSatelliteReport update(const GPSDecodedSatellites& source, uint64_t nowUs);
    /// Use the count-only value while the constellation sum is unavailable. A reported zero retires earlier usage.
    GPSSatelliteReport update(const GPSDecodedSatelliteUsage& source, uint64_t nowUs);
    /// Drops the counts that expired by @a nowUs. Poll on every receive, including those without satellite reports.
    /// @return the report when a count expired.
    std::optional<GPSSatelliteReport> expire(uint64_t nowUs);

private:
    struct Count
    {
        /// Zero when there is no fresh count.
        uint64_t receivedAtUs = 0;
        std::optional<int> value = std::nullopt;
    };

    struct Constellation
    {
        Count inView;
        Count used;
        QList<GPSSatellite> satellites;
        QList<int> usedIds;
    };

    struct Sources
    {
        Constellation scoped;
        Constellation combined;
    };

    static bool _accept(Count& count, uint64_t receivedAtUs, std::optional<int> value, uint64_t nowUs);
    bool _expire(uint64_t nowUs);
    void _rebuildView();
    GPSSatelliteReport _report() const;

    std::map<GPSConstellation, Sources> _constellations;
    Count _countOnlyUsed;
    uint64_t _lastZeroUsageUs = 0;
    GPSSatelliteReport _lastView;
};

}  // namespace GPSDecodedData
