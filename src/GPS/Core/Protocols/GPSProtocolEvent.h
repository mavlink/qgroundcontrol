#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

#include <QtCore/QByteArray>
#include <QtCore/QFlags>

#include "GPSReceiverReports.h"
#include "GPSType.h"

/// What a decode or receive cycle produced. Position and satellite updates are navigation data; activity is protocol
/// traffic that proves the receiver is talking, such as acknowledgements, diagnostics and corrections.
enum class GPSReceiveUpdate : uint8_t
{
    Position = 0x1,
    Satellites = 0x2,
    Activity = 0x4,
};
Q_DECLARE_FLAGS(GPSReceiveUpdates, GPSReceiveUpdate)
Q_DECLARE_OPERATORS_FOR_FLAGS(GPSReceiveUpdates)

/// Decoded navigation plus whether the producer accepted its velocity solution.
struct GPSDecodedPosition
{
    GPSNavigationValues navigation{};
    bool velocityValid{};
};

struct GPSDecodedSatellites
{
    static constexpr uint8_t MAX_CONSTELLATIONS = 8;

    GPSSatelliteSystem* ensureConstellation(GPSConstellation constellation)
    {
        const auto system = std::ranges::find(constellations, constellation, &GPSSatelliteSystem::constellation);
        if (system != constellations.end()) {
            return &*system;
        }
        if (constellations.size() >= MAX_CONSTELLATIONS) {
            return nullptr;
        }
        auto& added = constellations.emplaceBack();
        added.constellation = constellation;
        return &added;
    }

    void addSatellite(const GPSSatellite& satellite)
    {
        if (auto* system = ensureConstellation(satellite.constellation)) {
            ++system->inView;
            system->inUse = system->inUse.value_or(0) + (satellite.use == GPSSatellite::Use::Used ? 1 : 0);
            system->satellites.append(satellite);
        }
    }

    // Full snapshots retire omitted constellations. NMEA deltas preserve them.
    bool fullSnapshot = true;
    QList<GPSSatelliteSystem> constellations;
};

struct GPSDecodedSatelliteUsage
{
    uint64_t timestampUs = 0;
    std::optional<int> usedCount = std::nullopt;
    /// Original receipt of the fix this count amends, zero for ordinary satellite reports.
    uint64_t positionTimestampUs = 0;
};

/// A reported used-satellite count; receivers report UINT8_MAX and above when the count is unknown.
[[nodiscard]] inline std::optional<uint8_t> gpsSatellitesUsed(std::optional<unsigned> count)
{
    return count && *count < UINT8_MAX ? std::optional<uint8_t>(static_cast<uint8_t>(*count)) : std::nullopt;
}

/// One RTCM3 frame the receiver produced, including its header and CRC.
struct GPSRTCMFrame
{
    QByteArray bytes{};
    uint64_t receivedAtUs = 0;
};

/// The protocol a passive input decodes, published when it is identified and when it changes: the family whose native
/// protocol the stream carries, or GPSType::passive for standard NMEA.
struct GPSInputProtocol
{
    GPSType family = GPSType::passive;
};

using GPSProtocolEvent =
    std::variant<GPSDecodedPosition, GPSIntegrityReport, GPSHeadingReport, GPSDecodedSatellites, GPSDecodedSatelliteUsage, GPSSurveyReport, GPSRTCMFrame, GPSInputProtocol>;

/// Events decoded from one span of received bytes, in publication order.
struct GPSEventBatch
{
    std::vector<GPSProtocolEvent> events{};
    GPSReceiveUpdates updates{};
};
