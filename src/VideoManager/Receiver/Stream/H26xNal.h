#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>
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

/// Whether a NAL unit of @p type begins an access unit when it follows a picture's slices (H.264 7.4.1.2.3, H.265
/// 7.4.2.4.4). @p body is its first byte past the header.
constexpr bool startsAccessUnit(quint32 type, quint8 body, bool h265)
{
    // first_mb_in_slice is 0, or first_slice_segment_in_pic_flag is set: both read as a leading 1 bit.
    const bool firstSliceOfPicture = (body & 0x80U) != 0;
    if (h265) {
        if (isSlice(type, true)) {
            return firstSliceOfPicture;
        }
        return ((type >= kH265Vps) && (type <= kH265Delimiter)) || (type == kH265PrefixSei) || ((type >= 41) && (type <= 44)) || ((type >= 48) && (type <= 55));
    }
    if ((type == kH264SliceFirst) || (type == kH264SlicePartitionA) || (type == kH264SliceIdr)) {
        return firstSliceOfPicture;
    }
    return ((type >= kH264Sei) && (type <= kH264Delimiter)) || ((type >= 14) && (type <= 18));
}

/// Ahead of each NAL unit of a byte-stream.
inline constexpr QByteArrayView kStartCode("\0\0\1", 3);

/// @p payload without the bytes that keep start codes out of it.
inline QByteArray withoutEmulationPrevention(QByteArrayView payload)
{
    QByteArray bytes = payload.toByteArray();
    for (qsizetype i = 0; (i = bytes.indexOf(QByteArrayView("\0\0\3", 3), i)) >= 0; i += 2) {
        (void) bytes.remove(i + 2, 1);
    }
    return bytes;
}

/// @p bytes with them.
inline QByteArray withEmulationPrevention(QByteArrayView bytes)
{
    QByteArray payload;
    int zeros = 0;
    for (const char byte : bytes) {
        if ((zeros == 2) && (static_cast<quint8>(byte) <= 3)) {
            (void) payload.append('\3');
            zeros = 0;
        }
        (void) payload.append(byte);
        zeros = (byte == '\0') ? (zeros + 1) : 0;
    }
    return payload;
}

}  // namespace H26xNal
