#include "GPSDecodedData.h"

#include <algorithm>
#include <cmath>

#include "MonotonicClock.h"

namespace GPSDecodedData {

GPSPositionReport position(const GPSDecodedPosition& source, const GPSIntegrityReport& diagnostic, uint64_t nowUs, const GPSHeadingReport& heading)
{
    GPSPositionReport result{.navigation = source.navigation, .integrity = diagnostic};
    auto& navigation = result.navigation;
    navigation.fixType = gpsFixQualityFromValue(static_cast<int>(navigation.fixType));
    if (!source.velocityValid) {
        navigation.speedMetersPerSecond = NAN;
        navigation.courseRadians = NAN;
        navigation.courseAccuracyRadians = NAN;
        navigation.velocityDownMetersPerSecond = NAN;
    }
    if (heading.degrees >= 0 && heading.degrees <= 360 && MonotonicClock::fresh(heading.timestampUs, nowUs, GPSHeadingReport::FRESHNESS_TIMEOUT)) {
        navigation.headingDegrees = std::fmod(heading.degrees, 360.);
        navigation.headingAccuracyDegrees = heading.accuracyDegrees;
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
        // A snapshot retires omitted systems too. Validate the entire replacement before dropping any of them.
        const auto valid = [this, nowUs](const GPSSatelliteSystem& system) {
            return system.inViewTimestampUs >= _lastView.timestampUs && MonotonicClock::fresh(system.inViewTimestampUs, nowUs, FRESHNESS_TIMEOUT) &&
                (!system.inUseTimestampUs || MonotonicClock::fresh(system.inUseTimestampUs, nowUs, FRESHNESS_TIMEOUT));
        };
        if (source.constellations.isEmpty() || !std::ranges::all_of(source.constellations, valid)) {
            if (_expire(nowUs)) {
                _rebuildView();
            }
            return _report();
        }
        for (auto& [constellation, counts] : _constellations) {
            counts = {};
        }
    }
    constexpr int LIMIT = GPSSatellite::MAX_ID;
    for (const auto& native : source.constellations) {
        auto& sources = _constellations[native.constellation];
        auto& counts = native.combined ? sources.combined : sources.scoped;
        if (_accept(counts.inView, native.inViewTimestampUs, std::clamp(native.inView, 0, LIMIT), nowUs)) {
            counts.satellites = native.satellites;
            if (source.fullSnapshot) {
                std::ranges::sort(counts.satellites, {}, &GPSSatellite::id);
            }
        }
        const auto used = native.inUse ? std::optional<int>(std::clamp(*native.inUse, 0, LIMIT)) : std::nullopt;
        if (native.inUseTimestampUs >= _lastZeroUsageUs && _accept(counts.used, native.inUseTimestampUs, used, nowUs)) {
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
    bool usageChanged = accepted && (wasZero != (source.usedCount == 0));
    if (accepted && source.usedCount == 0) {
        // Retire earlier events now so a following GSA in the same read can reuse this timestamp.
        _lastZeroUsageUs = source.timestampUs;
        for (auto& [constellation, sources] : _constellations) {
            for (auto* counts : {&sources.scoped, &sources.combined}) {
                if (counts->used.receivedAtUs && counts->used.receivedAtUs <= source.timestampUs) {
                    usageChanged = usageChanged || counts->used.value != 0;
                    counts->used = {};
                }
            }
        }
    }
    if (_expire(nowUs) || usageChanged) {
        _rebuildView();
    }
    auto report = _report();
    if (accepted && source.positionTimestampUs && source.usedCount) {
        report.positionUsage = GPSSatelliteReport::PositionUsage{source.positionTimestampUs, *source.usedCount};
    }
    return report;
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
    for (auto& [constellation, sources] : _constellations) {
        for (auto* counts : {&sources.scoped, &sources.combined}) {
            expire(counts->inView);
            expire(counts->used);
            if (!counts->inView.receivedAtUs) {
                counts->satellites.clear();
            }
            if (!counts->used.receivedAtUs) {
                counts->usedIds.clear();
            }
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
    for (const auto& [constellation, sources] : _constellations) {
        // A receiver can send dedicated views but combined membership, or vice versa.
        const auto& view = sources.scoped.inView.receivedAtUs ? sources.scoped : sources.combined;
        const auto& membership = sources.scoped.used.receivedAtUs ? sources.scoped : sources.combined;
        report.timestampUs = std::max(report.timestampUs, view.inView.receivedAtUs);
        const auto usage = !membership.used.receivedAtUs && _countOnlyUsed.value == 0 ? std::optional<int>{0} : membership.used.value;
        const int visible = view.inView.value.value_or(0);
        if (visible == 0) {
            // A GSA can precede or outlive its GSV. Don't substitute the other systems' subtotal for the receiver count.
            if (usage.value_or(0) > 0) {
                usedKnown = false;
            }
            continue;
        }
        inView += visible;
        report.constellations.append({constellation, visible, usage});
        for (auto satellite : view.satellites) {
            if (!usage) {
                satellite.use = GPSSatellite::Use::Unknown;
            } else if (*usage == 0) {
                satellite.use = GPSSatellite::Use::Unused;
            } else if (satellite.use == GPSSatellite::Use::Unknown) {
                satellite.use = membership.usedIds.contains(satellite.id) ? GPSSatellite::Use::Used : GPSSatellite::Use::Unused;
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
