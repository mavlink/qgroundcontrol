#pragma once

#include <QtCore/QtTypes>

/// NAL unit types (ITU-T H.264 and H.265, table 7-1).
namespace H26xNal {

// Slices are the types from the first to the last one named here.
inline constexpr quint32 kH264SliceFirst = 1;
inline constexpr quint32 kH264SlicePartitionA = 2;
inline constexpr quint32 kH264SliceIdr = 5;
inline constexpr quint32 kH264Sei = 6;
inline constexpr quint32 kH264Sps = 7;
inline constexpr quint32 kH264Pps = 8;
inline constexpr quint32 kH264Delimiter = 9;

// BLA and IDR pictures. A CRA picture after them goes on with their sequence.
inline constexpr quint32 kH265SequenceStartFirst = 16;
inline constexpr quint32 kH265SequenceStartLast = 20;
inline constexpr quint32 kH265SliceLast = 31;
inline constexpr quint32 kH265Vps = 32;
inline constexpr quint32 kH265Sps = 33;
inline constexpr quint32 kH265Pps = 34;
inline constexpr quint32 kH265Delimiter = 35;
inline constexpr quint32 kH265PrefixSei = 39;

/// The type of the NAL unit whose header starts with @p header.
constexpr quint32 typeOf(quint8 header, bool h265)
{
    return h265 ? ((header >> 1) & 0x3FU) : (header & 0x1FU);
}

constexpr bool isSlice(quint32 type, bool h265)
{
    return h265 ? (type <= kH265SliceLast) : ((type >= kH264SliceFirst) && (type <= kH264SliceIdr));
}

}  // namespace H26xNal
