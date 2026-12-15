#include "GPSDecodedData.h"

#include <algorithm>
#include <cmath>

#include "MonotonicClock.h"

namespace GPSDecodedData {

GPSPositionReport position(const GPSDecodedPosition& source, const GPSIntegrityReport& diagnostic, uint64_t nowUs)
{
    GPSPositionReport result{.navigation = source.navigation, .integrity = diagnostic};
    auto& navigation = result.navigation;
    navigation.fixType = gpsFixQualityFromValue(static_cast<int>(navigation.fixType));
    if (!source.velocityValid) {
        navigation.speedMetersPerSecond = NAN;
        navigation.courseRadians = NAN;
    }
    auto& integrity = result.integrity;
    integrity.jamming.state = GPSIntegrityReport::jammingStateFromValue(static_cast<int>(diagnostic.jamming.state));
    integrity.spoofing.state = GPSIntegrityReport::spoofingStateFromValue(static_cast<int>(diagnostic.spoofing.state));
    // Navigation epochs retain their first receipt; diagnostics may arrive before that epoch is published.
    integrity = integrity.freshAt(nowUs ? nowUs : std::max(navigation.timestampUs, diagnostic.timestampUs));
    return result;
}

GPSSatelliteReport SatelliteCounts::update(const GPSDecodedSatellites& source, uint64_t nowUs)
{
    if (source.fullSnapshot) {
        for (auto& [constellation, counts] : _constellations) {
            counts = {};
        }
    }
    constexpr int LIMIT = GPSSatellite::MAX_ID;
    for (const auto& native : source.constellations) {
        auto& counts = _constellations[native.constellation];
        if (_accept(counts.inView, native.inViewTimestampUs, std::clamp(native.inView, 0, LIMIT), nowUs)) {
            counts.satellites = native.satellites;
            if (source.fullSnapshot) {
                std::ranges::sort(counts.satellites, {}, &GPSSatellite::id);
            }
        }
        const auto used = native.inUse ? std::optional<int>(std::clamp(*native.inUse, 0, LIMIT)) : std::nullopt;
        if (_accept(counts.used, native.inUseTimestampUs, used, nowUs)) {
            counts.usedIds = native.usedIds;
        }
    }
    (void) _expire(nowUs);
    _rebuildView();
    return _report();
}

GPSSatelliteReport SatelliteCounts::update(const GPSDecodedSatelliteUsage& source, uint64_t nowUs)
{
    const bool wasZero = _countOnlyUsed.value == 0;
    const bool accepted = _accept(_countOnlyUsed, source.timestampUs, source.usedCount, nowUs);
    if (accepted && source.usedCount == 0) {
        // A combined no-fix sentence can precede publication of a previously assembled GSA.
        _lastZeroUsageUs = source.timestampUs;
    }
    if (_expire(nowUs) || (accepted && (wasZero || source.usedCount == 0))) {
        _rebuildView();
    }
    return _report();
}

std::optional<GPSSatelliteReport> SatelliteCounts::expire(uint64_t nowUs)
{
    if (!_expire(nowUs)) {
        return std::nullopt;
    }
    _rebuildView();
    return _report();
}

bool SatelliteCounts::_accept(Count& count, uint64_t receivedAtUs, std::optional<int> value, uint64_t nowUs)
{
    if (receivedAtUs >= count.receivedAtUs && MonotonicClock::fresh(receivedAtUs, nowUs, SatelliteCounts::FRESHNESS_TIMEOUT)) {
        count = {receivedAtUs, value};
        return true;
    }
    return false;
}

bool SatelliteCounts::_expire(uint64_t nowUs)
{
    bool expired = false;
    const auto expire = [nowUs, &expired](Count& count) {
        if (count.receivedAtUs && !MonotonicClock::fresh(count.receivedAtUs, nowUs, FRESHNESS_TIMEOUT)) {
            count = {};
            expired = true;
        }
    };
    expire(_countOnlyUsed);
    for (auto& [constellation, counts] : _constellations) {
        expire(counts.inView);
        expire(counts.used);
        if (!counts.inView.receivedAtUs) {
            counts.satellites.clear();
        }
        if (!counts.used.receivedAtUs) {
            counts.usedIds.clear();
        }
    }
    return expired;
}

GPSSatelliteReport SatelliteCounts::_report() const
{
    // Position fixes can arrive much faster than sky reports. Share the most recent view with each count.
    auto report = _lastView;
    if (!report.used) {
        report.used = _countOnlyUsed.value;
    }
    return report;
}

void SatelliteCounts::_rebuildView()
{
    _lastView = {};
    auto& report = _lastView;
    int inView = 0;
    int used = 0;
    bool usedKnown = true;
    for (const auto& [constellation, counts] : _constellations) {
        report.timestampUs = std::max(report.timestampUs, counts.inView.receivedAtUs);
        auto usage = counts.used.value;
        if (_lastZeroUsageUs && counts.used.receivedAtUs <= _lastZeroUsageUs) {
            // A recovered fix can report its total before it identifies the satellites in use.
            usage = _countOnlyUsed.value == 0 ? std::optional<int>{0} : std::nullopt;
        }
        const int visible = counts.inView.value.value_or(0);
        if (visible == 0) {
            // A GSA can precede or outlive its GSV. Don't substitute the other systems' subtotal for the receiver count.
            if (usage.value_or(0) > 0) {
                usedKnown = false;
            }
            continue;
        }
        inView += visible;
        report.constellations.append({constellation, visible, usage});
        for (auto satellite : counts.satellites) {
            if (report.satellites.size() == GPSSatelliteReport::MAX_SATELLITES) {
                break;
            }
            if (!usage) {
                satellite.use = GPSSatellite::Use::Unknown;
            } else if (*usage == 0) {
                satellite.use = GPSSatellite::Use::Unused;
            } else if (satellite.use == GPSSatellite::Use::Unknown) {
                satellite.use = counts.usedIds.contains(satellite.id) ? GPSSatellite::Use::Used : GPSSatellite::Use::Unused;
            }
            report.satellites.append(satellite);
        }
        if (usage) {
            used += *usage;
        } else {
            usedKnown = false;
        }
    }
    if (report.timestampUs) {
        report.inView = inView;
        if (usedKnown) {
            report.used = used;
        }
    }
}

}  // namespace GPSDecodedData
