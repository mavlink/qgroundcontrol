#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <optional>

#include <QtCore/QByteArray>

#include "Protocols/Support/ProtocolTestPackets.h"

/// RTCM frames whose fields the GPS suites choose.
namespace GPSTest {

/// ECEF components and antenna height in RTCM's 0.1 mm units.
inline QByteArray rtcmEcefStation(int64_t x, int64_t y, int64_t z, bool nonPhysical = false, std::optional<uint16_t> antennaHeight = {}, uint16_t stationId = 0)
{
    QByteArray payload(19, '\0');
    payload[0] = 0x3e;
    payload[1] = static_cast<char>((antennaHeight ? 0xe0 : 0xd0) | ((stationId >> 8) & 0xf));
    payload[2] = static_cast<char>(stationId);
    int index = 4;
    for (const int64_t component : {x, y, z}) {
        // The high two bits of each five-byte field are indicators.
        for (int byte = 4; byte >= 0; --byte) {
            payload[index++] = static_cast<char>((component >> (8 * byte)) & (byte == 4 ? 0x3f : 0xff));
        }
    }
    if (nonPhysical) {
        payload[4] |= 0x40;
    }
    if (antennaHeight) {
        payload.append(static_cast<char>(*antennaHeight >> 8));
        payload.append(static_cast<char>(*antennaHeight));
    }
    return rtcmBytes(payload);
}

inline QByteArray rtcmEquatorStation(int ellipsoidHeight, bool nonPhysical = false, std::optional<uint16_t> antennaHeight = {}, uint16_t stationId = 0)
{
    return rtcmEcefStation(63781370000LL + ellipsoidHeight, 0, 0, nonPhysical, antennaHeight, stationId);
}

/// What an MSM frame's header says of its observations.
struct RtcmMsmFields
{
    uint64_t satelliteMask = 0;
    uint32_t signalMask = 0x80000000;
    uint32_t epochTime = 0;
    bool moreMessages = false;
    uint16_t stationId = 0;
    uint64_t cellMask = UINT64_MAX;
};

/// The satellite mask of the first @a count satellites.
constexpr uint64_t rtcmMsmSatellites(int count)
{
    return count > 0 && count <= 64 ? ~uint64_t{0} << (64 - count) : 0;
}

/// Recompute the length and CRC after cutting an observation payload short.
inline QByteArray rtcmTruncatedPayload(QByteArrayView frame, qsizetype payloadBytes)
{
    return rtcmBytes(frame.sliced(3, payloadBytes));
}

inline QByteArray rtcmLegacyObservation(uint16_t messageId, int satellites = 1)
{
    constexpr std::array gpsBits{58, 74, 101, 125};
    constexpr std::array glonassBits{64, 79, 107, 130};
    const bool gps = messageId < 1009;
    const int bits = gps ? 64 + satellites * gpsBits.at(messageId - 1001) : 61 + satellites * glonassBits.at(messageId - 1009);
    QByteArray payload((bits + 7) / 8, '\0');
    payload[0] = static_cast<char>(messageId >> 4);
    payload[1] = static_cast<char>(messageId << 4);
    const auto count = satellites << (gps ? 4 : 7);
    payload[6] = static_cast<char>(count >> 8);
    payload[7] = static_cast<char>(count);
    return rtcmBytes(payload);
}

/// Construct the measurement blocks from the widths of the individual RTCM fields.
constexpr int rtcmMsmMeasurementBits(int type, int satellites, int cells)
{
    const bool rate = type == 5 || type == 7;
    const bool extended = type >= 6;
    const int range = 10 + (type >= 4 ? 8 : 0) + (rate ? 4 + 14 : 0);
    const int pseudorange = type == 2 ? 0 : (extended ? 20 : 15);
    const int phase = type == 1 ? 0 : (extended ? 24 + 10 + 1 : 22 + 4 + 1);
    const int strength = type < 4 ? 0 : (extended ? 10 : 6);
    return satellites * range + cells * (pseudorange + phase + strength + (rate ? 15 : 0));
}

/// An MSM frame with complete, zero-filled measurements. Set unused header fields to catch bit offsets.
inline QByteArray rtcmMsmFrame(uint16_t messageId, const RtcmMsmFields& fields)
{
    QByteArray payload;
    int size = 0;
    const auto put = [&payload, &size](uint64_t value, int width) {
        for (int bit = width - 1; bit >= 0; --bit, ++size) {
            if (size % 8 == 0) {
                payload.append('\0');
            }
            payload.back() = static_cast<char>(payload.back() | (((value >> bit) & 1) << (7 - size % 8)));
        }
    };
    put(messageId, 12);
    put(fields.stationId, 12);
    put(fields.epochTime, 30);
    put(fields.moreMessages ? 1 : 0, 1);
    put(0x7, 3);   // issue of data station
    put(0x7f, 7);  // reserved
    put(0x3, 2);   // clock steering
    put(0x3, 2);   // external clock
    put(0x1, 1);   // divergence-free smoothing
    put(0x7, 3);   // smoothing interval
    put(fields.satelliteMask, 64);
    put(fields.signalMask, 32);
    const int satellites = std::popcount(fields.satelliteMask);
    const int cells = satellites * std::popcount(fields.signalMask);
    int activeCells = 0;
    for (int cell = 0; cell < cells; ++cell) {
        const bool active = cell < 64 && ((fields.cellMask >> cell) & 1U);
        put(active, 1);
        activeCells += active;
    }
    size += rtcmMsmMeasurementBits(messageId % 10, satellites, activeCells);
    payload.resize((size + 7) / 8, '\0');
    return rtcmBytes(payload);
}

/// An MSM7 frame of @a messageId, such as 1077 for GPS, with the first @a satellites satellites at @a epochTime.
inline QByteArray rtcmMsmFrame(uint16_t messageId, int satellites, uint32_t epochTime = 0)
{
    return rtcmMsmFrame(messageId, {.satelliteMask = rtcmMsmSatellites(satellites), .epochTime = epochTime});
}

}  // namespace GPSTest
