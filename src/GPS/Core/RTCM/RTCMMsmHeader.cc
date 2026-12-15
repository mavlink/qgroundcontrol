#include "RTCMMsmHeader.h"

#include <array>
#include <cstddef>
#include <span>

#include "RTCMFramer.h"

namespace {

/// Each constellation has ten message numbers from 1071 on, of which the first seven are MSM1 to MSM7.
constexpr uint16_t MSM_FIRST_MESSAGE = 1071;
constexpr uint16_t MSM_MESSAGES_PER_CONSTELLATION = 10;
constexpr uint8_t MSM_TYPE_COUNT = 7;
constexpr std::array MSM_CONSTELLATIONS{
    GPSConstellation::GPS, GPSConstellation::GLONASS, GPSConstellation::Galileo, GPSConstellation::SBAS, GPSConstellation::QZSS, GPSConstellation::BeiDou, GPSConstellation::NavIC};

// Widths of the satellite data and each occupied signal cell, in order from MSM1 to MSM7.
constexpr std::array<size_t, MSM_TYPE_COUNT> MSM_SATELLITE_BITS{10, 10, 10, 18, 36, 18, 36};
constexpr std::array<size_t, MSM_TYPE_COUNT> MSM_CELL_BITS{15, 27, 42, 48, 63, 65, 80};

/// Bit positions in the payload. Between the multiple message bit and the masks lie 18 bits about the data's issue,
/// the receiver clock and the smoothing.
constexpr size_t MSM_EPOCH_OFFSET = 24;
constexpr size_t MSM_EPOCH_BITS = 30;
constexpr size_t MSM_MORE_MESSAGES_OFFSET = 54;
constexpr size_t MSM_SATELLITE_MASK_OFFSET = 73;
constexpr size_t MSM_SATELLITE_MASK_BITS = 64;
constexpr size_t MSM_SIGNAL_MASK_OFFSET = 137;
constexpr size_t MSM_SIGNAL_MASK_BITS = 32;
constexpr size_t MSM_CELL_MASK_OFFSET = 169;

/// The @a width bits, at most 64, at bit @a offset of @a payload, which holds them.
[[nodiscard]] constexpr uint64_t msmField(std::span<const uint8_t> payload, size_t offset, size_t width)
{
    uint64_t value = 0;
    for (size_t bit = offset; bit < offset + width; ++bit) {
        value = (value << 1) | ((payload[bit / 8] >> (7 - bit % 8)) & 1U);
    }
    return value;
}

}  // namespace

std::optional<RTCMMsmHeader> RTCMMsmHeader::fromFrame(QByteArrayView frame)
{
    const uint16_t messageId = RTCMFramer::frameMessageId(frame);
    if (messageId < MSM_FIRST_MESSAGE) {
        return std::nullopt;
    }
    const size_t constellation = (messageId - MSM_FIRST_MESSAGE) / MSM_MESSAGES_PER_CONSTELLATION;
    const auto type = static_cast<uint8_t>((messageId - MSM_FIRST_MESSAGE) % MSM_MESSAGES_PER_CONSTELLATION + 1);
    if (constellation >= MSM_CONSTELLATIONS.size() || type > MSM_TYPE_COUNT || !RTCMFramer::isValidFrame(frame)) {
        return std::nullopt;
    }
    const std::span<const uint8_t> payload(
        reinterpret_cast<const uint8_t*>(frame.data()) + RTCMFramer::HEADER_SIZE, static_cast<size_t>(frame.size()) - RTCMFramer::HEADER_SIZE - RTCMFramer::CRC_SIZE);
    const size_t payloadBits = payload.size() * 8;
    if (payloadBits < MSM_CELL_MASK_OFFSET) {
        return std::nullopt;
    }
    RTCMMsmHeader header;
    header.constellation = MSM_CONSTELLATIONS[constellation];
    header.msmType = type;
    header.stationId = RTCMFramer::frameStationId(frame);
    header.epochTime = static_cast<uint32_t>(msmField(payload, MSM_EPOCH_OFFSET, MSM_EPOCH_BITS));
    header.moreMessages = msmField(payload, MSM_MORE_MESSAGES_OFFSET, 1) != 0;
    header.satelliteMask = msmField(payload, MSM_SATELLITE_MASK_OFFSET, MSM_SATELLITE_MASK_BITS);
    header.signalMask = static_cast<uint32_t>(msmField(payload, MSM_SIGNAL_MASK_OFFSET, MSM_SIGNAL_MASK_BITS));
    const size_t satellites = header.satelliteCount();
    const size_t signalsPerSatellite = std::popcount(header.signalMask);
    const size_t cells = satellites * signalsPerSatellite;
    if (cells > MAX_CELLS || payloadBits < MSM_CELL_MASK_OFFSET + cells) {
        return std::nullopt;
    }
    // A satellite in the header may have no signal cells set. Count only satellites with observations.
    size_t offset = MSM_CELL_MASK_OFFSET;
    size_t activeCells = 0;
    for (uint64_t bit = uint64_t{1} << 63; bit; bit >>= 1) {
        if (header.satelliteMask & bit) {
            const auto mask = msmField(payload, offset, signalsPerSatellite);
            activeCells += std::popcount(mask);
            if (mask) {
                header.observedMask |= bit;
            }
            offset += signalsPerSatellite;
        }
    }
    if (payloadBits < offset + satellites * MSM_SATELLITE_BITS[type - 1] + activeCells * MSM_CELL_BITS[type - 1]) {
        return std::nullopt;
    }
    return header;
}
