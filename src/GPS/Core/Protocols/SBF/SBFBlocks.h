// Block layouts as the Septentrio SBF reference guide defines them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>

#include "Checksums.h"
#include "WireFields.h"

/// Offsets count from a block's first sync byte, so a whole block decodes directly. Each layout ends
/// at the last field QGC reads, which is the shortest block QGC can decode.
namespace SBF {

inline constexpr uint8_t SYNC1 = 0x24;
inline constexpr uint8_t SYNC2 = 0x40;

/// Starts every block. The CRC covers id through the end of the block; length counts the whole block.
struct BlockHeader
{
    uint16_t sync;
    uint16_t crc;
    uint16_t id;
    uint16_t length;

    /// Bits 0-12 of the id; bits 13-15 are the block revision.
    [[nodiscard]] constexpr uint16_t number() const { return static_cast<uint16_t>(id & 0x1fff); }
};

}  // namespace SBF

namespace SBF::BlockId {

inline constexpr uint16_t PVT_GEODETIC = 4007;
inline constexpr uint16_t RECEIVER_STATUS = 4014;
inline constexpr uint16_t RF_STATUS = 4092;
inline constexpr uint16_t ATT_EULER = 5938;
inline constexpr uint16_t ATT_COV_EULER = 5939;

}  // namespace SBF::BlockId

namespace SBF {

struct PVTGeodetic
{
    uint32_t tow;
    uint16_t wnc;
    uint8_t mode;
    uint8_t error;
    double latitude;
    double longitude;
    double height;
    float undulation;
    float vn;
    float ve;
    float vu;
    float cog;
    uint8_t datum;
    uint8_t nrSV;
    uint16_t meanCorrAge;  ///< 0.01 s
    uint16_t hAccuracy;
    uint16_t vAccuracy;

    [[nodiscard]] constexpr uint8_t modeType() const { return static_cast<uint8_t>(mode & 0x0f); }

    [[nodiscard]] constexpr bool modeAutoSet() const { return (mode & 0x40) != 0; }

    [[nodiscard]] constexpr bool mode2D() const { return (mode & 0x80) != 0; }
};

struct ReceiverStatus
{
    uint32_t rxState;
    uint32_t rxError;

    /// An active antenna draws current. A passive one, or one behind a splitter, does not.
    [[nodiscard]] constexpr bool antennaPowered() const { return (rxState & 0x02) != 0; }

    [[nodiscard]] constexpr bool antennaOvercurrent() const { return (rxError & 0x20) != 0; }

    /// Output was lost in the last second because a connection could not carry it.
    [[nodiscard]] constexpr bool outputCongested() const { return (rxError & 0x40) != 0; }
};

struct RFStatus
{
    uint8_t bandCount;
    uint8_t bandLength;
    uint8_t flags;  ///< signals may not be authentic in bit 0, navigation message authentication failed in bit 1
};

/// One band of RFStatus with interference, or with a notch filter set by hand.
struct RFBand
{
    static constexpr uint8_t INTERFERENCE_CANCELED = 2;
    static constexpr uint8_t INTERFERENCE_PRESENT = 8;

    uint8_t info;

    [[nodiscard]] constexpr uint8_t mode() const { return static_cast<uint8_t>(info & 0x0f); }
};

struct AttEuler
{
    uint32_t tow;
    uint16_t wnc;
    uint8_t error;
    uint16_t mode;
    float heading;

    /// The baseline between the first two antennas has a solution with fixed ambiguities, with or without a third.
    [[nodiscard]] constexpr bool headingFixed() const { return (error & 0x83) == 0 && (mode == 2 || mode == 4); }
};

struct AttCovEuler
{
    uint32_t tow;
    uint16_t wnc;
    float headingVariance;  ///< deg^2
};

}  // namespace SBF

namespace Wire {

template <>
struct Layout<SBF::BlockHeader>
{
    using T = SBF::BlockHeader;
    static constexpr size_t SIZE = 8;
    static constexpr auto FIELDS = std::tuple{Field<&T::sync, 0>{}, Field<&T::crc, 2>{}, Field<&T::id, 4>{}, Field<&T::length, 6>{}};
};

template <>
struct Layout<SBF::PVTGeodetic>
{
    using T = SBF::PVTGeodetic;
    static constexpr size_t SIZE = 94;
    static constexpr auto FIELDS = std::tuple{
        Field<&T::tow, 8>{},     Field<&T::wnc, 12>{},        Field<&T::mode, 14>{},        Field<&T::error, 15>{},     Field<&T::latitude, 16>{},  Field<&T::longitude, 24>{},
        Field<&T::height, 32>{}, Field<&T::undulation, 40>{}, Field<&T::vn, 44>{},          Field<&T::ve, 48>{},        Field<&T::vu, 52>{},        Field<&T::cog, 56>{},
        Field<&T::datum, 73>{},  Field<&T::nrSV, 74>{},       Field<&T::meanCorrAge, 78>{}, Field<&T::hAccuracy, 90>{}, Field<&T::vAccuracy, 92>{},
    };
};

template <>
struct Layout<SBF::ReceiverStatus>
{
    using T = SBF::ReceiverStatus;
    static constexpr size_t SIZE = 28;
    static constexpr auto FIELDS = std::tuple{Field<&T::rxState, 20>{}, Field<&T::rxError, 24>{}};
};

/// The bands follow at SIZE, each RFStatus::bandLength apart.
template <>
struct Layout<SBF::RFStatus>
{
    using T = SBF::RFStatus;
    static constexpr size_t SIZE = 20;
    static constexpr auto FIELDS = std::tuple{Field<&T::bandCount, 14>{}, Field<&T::bandLength, 15>{}, Field<&T::flags, 16>{}};
};

template <>
struct Layout<SBF::RFBand>
{
    using T = SBF::RFBand;
    static constexpr size_t SIZE = 7;
    static constexpr auto FIELDS = std::tuple{Field<&T::info, 6>{}};
};

template <>
struct Layout<SBF::AttEuler>
{
    using T = SBF::AttEuler;
    static constexpr size_t SIZE = 24;
    static constexpr auto FIELDS = std::tuple{Field<&T::tow, 8>{}, Field<&T::wnc, 12>{}, Field<&T::error, 15>{}, Field<&T::mode, 16>{}, Field<&T::heading, 20>{}};
};

template <>
struct Layout<SBF::AttCovEuler>
{
    using T = SBF::AttCovEuler;
    static constexpr size_t SIZE = 20;
    static constexpr auto FIELDS = std::tuple{Field<&T::tow, 8>{}, Field<&T::wnc, 12>{}, Field<&T::headingVariance, 16>{}};
};

}  // namespace Wire

static_assert(Wire::VALID_LAYOUT<SBF::BlockHeader>);
static_assert(Wire::VALID_LAYOUT<SBF::PVTGeodetic>);
static_assert(Wire::VALID_LAYOUT<SBF::ReceiverStatus>);
static_assert(Wire::VALID_LAYOUT<SBF::RFStatus>);
static_assert(Wire::VALID_LAYOUT<SBF::RFBand>);
static_assert(Wire::VALID_LAYOUT<SBF::AttEuler>);
static_assert(Wire::VALID_LAYOUT<SBF::AttCovEuler>);

namespace SBF {

/// The header of a block candidate whose length fits the candidate and whose CRC matches; nullopt otherwise.
[[nodiscard]] inline std::optional<BlockHeader> checkedHeader(std::span<const uint8_t> block)
{
    // The block CRC covers everything from the id field to the end of the block.
    constexpr size_t CRC_START = 4;
    if (block.size() < Wire::SIZE<BlockHeader>) {
        return std::nullopt;
    }
    const auto header = Wire::decode<BlockHeader>(block);
    if (header.length < Wire::SIZE<BlockHeader> || header.length > block.size() || header.crc != QGC::crc16Xmodem(block.subspan(CRC_START, header.length - CRC_START))) {
        return std::nullopt;
    }
    return header;
}

}  // namespace SBF
