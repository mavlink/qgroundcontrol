#include "H265FrameOrder.h"

#include <QtCore/QtEndian>

#include "H26xBitReader.h"
#include "H26xNal.h"

namespace {

// Ahead of the record's arrays of NAL units; the last byte is their number.
constexpr qsizetype kH265RecordHeader = 23;
constexpr qsizetype kH265NalHeader = 2;
constexpr int kH265ProfileBits = 88;
constexpr int kH265LevelBits = 8;
constexpr quint32 kH265MaxSubLayers = 7;

/// Whether the sequence parameter set @p payload (a NAL unit past its header; ITU-T H.265, 7.3.2.2) tells so.
bool h265SpsKeepsOrder(QByteArrayView payload)
{
    const QByteArray bytes = H26xNal::withoutEmulationPrevention(payload);
    H26xBitReader reader(bytes);
    (void) reader.bits(4);
    const quint32 subLayers = reader.bits(3);  // Past the first
    (void) reader.flag();
    if (subLayers >= kH265MaxSubLayers) {
        return false;
    }

    (void) reader.bits(kH265ProfileBits + kH265LevelBits);
    quint32 subLayerBits = 0;
    for (quint32 layer = 0; layer < subLayers; ++layer) {
        subLayerBits += reader.flag() ? kH265ProfileBits : 0;
        subLayerBits += reader.flag() ? kH265LevelBits : 0;
    }
    if (subLayers > 0) {
        (void) reader.bits(static_cast<int>(2 * (8 - subLayers)));
    }
    (void) reader.bits(static_cast<int>(subLayerBits));

    (void) reader.number();
    if (reader.number() == 3) {  // Chroma format
        (void) reader.flag();
    }
    (void) reader.number();
    (void) reader.number();
    if (reader.flag()) {  // Cropping
        for (int side = 0; side < 4; ++side) {
            (void) reader.number();
        }
    }
    (void) reader.number();
    (void) reader.number();
    (void) reader.number();
    // For each sub-layer, or for all of them. The last one's holds for the whole stream.
    quint32 reordered = 0;
    for (quint32 layer = reader.flag() ? 0 : subLayers; layer <= subLayers; ++layer) {
        (void) reader.number();
        reordered = reader.number();
        (void) reader.number();
    }
    return (reordered == 0) && !reader.failed();
}

}  // namespace

bool h265FramesKeepOrder(QByteArrayView record)
{
    if (record.size() < kH265RecordHeader) {
        return false;
    }
    bool told = false;
    const auto arrays = static_cast<quint8>(record[kH265RecordHeader - 1]);
    record = record.sliced(kH265RecordHeader);
    for (int array = 0; array < arrays; ++array) {
        if (record.size() < 3) {
            return false;
        }
        const quint32 type = static_cast<quint8>(record.front()) & 0x3FU;
        const auto units = qFromBigEndian<quint16>(record.data() + 1);
        record = record.sliced(3);
        for (int unit = 0; unit < units; ++unit) {
            const qsizetype size = (record.size() < 2) ? 0 : qFromBigEndian<quint16>(record.data());
            if ((size < kH265NalHeader) || (record.size() < (2 + size))) {
                return false;
            }
            if (type == H26xNal::kH265Sps) {
                if (!h265SpsKeepsOrder(record.sliced(2 + kH265NalHeader, size - kH265NalHeader))) {
                    return false;
                }
                told = true;
            }
            record = record.sliced(2 + size);
        }
    }
    return told;
}
