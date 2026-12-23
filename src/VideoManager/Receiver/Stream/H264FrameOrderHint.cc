#include "H264FrameOrderHint.h"

#include <algorithm>
#include <array>
#include <bit>
#include <optional>

#include "H26xBitReader.h"
#include "H26xNal.h"

namespace {

// Profiles whose parameter set tells the chroma format, bit depths and scaling lists.
constexpr std::array<quint32, 13> kH264HighProfiles{44, 83, 86, 100, 110, 118, 122, 128, 134, 135, 138, 139, 244};
constexpr quint32 kH264ExtendedSar = 255;
constexpr quint32 kH264MaxFrameBuffers = 16;

class H264BitWriter
{
public:
    /// Goes on after the first @p count bits of @p bytes.
    H264BitWriter(QByteArrayView bytes, qsizetype count)
        : _bytes(bytes.first((count + 7) / 8).toByteArray())
        , _count(count)
    {
        if (const int used = static_cast<int>(count % 8); used != 0) {
            _bytes.back() = static_cast<char>(static_cast<quint8>(_bytes.back()) & (0xFFU << (8 - used)));
        }
    }

    void bits(quint32 value, int count)
    {
        for (int i = count - 1; i >= 0; --i) {
            if ((_count % 8) == 0) {
                _bytes.append('\0');
            }
            _bytes.back() = static_cast<char>(static_cast<quint8>(_bytes.back()) | (((value >> i) & 1U) << (7 - (_count % 8))));
            ++_count;
        }
    }

    void number(quint32 value) { bits(value + 1, (2 * std::bit_width(value + 1)) - 1); }

    const QByteArray& bytes() const { return _bytes; }

private:
    QByteArray _bytes;
    qsizetype _count = 0;
};

void skipH264ScalingLists(H26xBitReader& reader, int lists)
{
    for (int list = 0; list < lists; ++list) {
        if (!reader.flag()) {
            continue;
        }
        int last = 8;
        for (int left = (list < 6) ? 16 : 64; (left > 0) && !reader.failed(); --left) {
            const int next = (last + reader.signedNumber()) & 0xFF;
            if (next == 0) {
                break;
            }
            last = next;
        }
    }
}

void skipH264HrdParameters(H26xBitReader& reader)
{
    const quint32 schedules = reader.number() + 1;
    (void) reader.bits(8);
    for (quint32 i = 0; (i < schedules) && !reader.failed(); ++i) {
        (void) reader.number();
        (void) reader.number();
        (void) reader.flag();
    }
    (void) reader.bits(20);
}

/// Up to the flag that tells whether the VUI has a bitstream restriction, its last part.
void skipH264VuiToRestriction(H26xBitReader& reader)
{
    if (reader.flag() && (reader.bits(8) == kH264ExtendedSar)) {
        (void) reader.bits(32);
    }
    if (reader.flag()) {  // Overscan
        (void) reader.flag();
    }
    if (reader.flag()) {  // Video signal type
        (void) reader.bits(4);
        if (reader.flag()) {
            (void) reader.bits(24);
        }
    }
    if (reader.flag()) {  // Chroma sample location
        (void) reader.number();
        (void) reader.number();
    }
    if (reader.flag()) {  // Timing
        (void) reader.bits(32);
        (void) reader.bits(32);
        (void) reader.flag();
    }
    const bool nalHrd = reader.flag();
    if (nalHrd) {
        skipH264HrdParameters(reader);
    }
    const bool vclHrd = reader.flag();
    if (vclHrd) {
        skipH264HrdParameters(reader);
    }
    if (nalHrd || vclHrd) {
        (void) reader.flag();
    }
    (void) reader.flag();  // pic_struct_present_flag
}

/// The sequence parameter set @p payload (a NAL unit past its header) with the hint; nullopt when it needs none, tells of
/// reordered frames, or can't be read.
std::optional<QByteArray> hintedH264Sps(QByteArrayView payload, H264FrameOrderHint::FrameBuffers buffers)
{
    const QByteArray bytes = H26xNal::withoutEmulationPrevention(payload);
    H26xBitReader reader(bytes);
    const quint32 profile = reader.bits(8);
    (void) reader.bits(16);  // Constraints and level
    (void) reader.number();
    if (std::ranges::find(kH264HighProfiles, profile) != kH264HighProfiles.end()) {
        const quint32 chromaFormat = reader.number();
        if (chromaFormat == 3) {
            (void) reader.flag();
        }
        (void) reader.number();
        (void) reader.number();
        (void) reader.flag();
        if (reader.flag()) {
            skipH264ScalingLists(reader, (chromaFormat == 3) ? 12 : 8);
        }
    }
    (void) reader.number();
    const quint32 orderCountType = reader.number();
    if (orderCountType == 0) {
        (void) reader.number();
    } else if (orderCountType == 1) {
        (void) reader.flag();
        (void) reader.number();
        (void) reader.number();
        const quint32 cycle = reader.number();
        for (quint32 i = 0; (i < cycle) && !reader.failed(); ++i) {
            (void) reader.number();
        }
    }
    const quint32 referenceFrames = reader.number();
    (void) reader.flag();
    (void) reader.number();
    (void) reader.number();
    if (!reader.flag()) {  // frame_mbs_only_flag
        (void) reader.flag();
    }
    (void) reader.flag();
    if (reader.flag()) {  // Cropping
        for (int side = 0; side < 4; ++side) {
            (void) reader.number();
        }
    }

    const bool oneSpare = (buffers == H264FrameOrderHint::FrameBuffers::OneSpare);
    const quint32 frameBuffers = std::min(std::max(referenceFrames, 1U) + (oneSpare ? 1U : 0U), kH264MaxFrameBuffers);
    qsizetype end = reader.position();
    const bool vui = reader.flag();
    bool restricted = false;
    if (vui) {
        skipH264VuiToRestriction(reader);
        end = reader.position();
        restricted = reader.flag();
    }
    if (restricted) {
        (void) reader.flag();
        for (int limit = 0; limit < 4; ++limit) {
            (void) reader.number();
        }
        const bool reordered = reader.number() > 0;
        end = reader.position();
        const quint32 told = reader.number();
        if (reordered || (oneSpare ? (told >= frameBuffers) : (told <= frameBuffers))) {
            return std::nullopt;
        }
    }
    if (reader.failed()) {
        return std::nullopt;
    }

    H264BitWriter writer(bytes, end);
    if (!vui) {
        writer.bits(0b1'0000'0000, 9);  // A VUI with none of its other parts
    }
    if (!restricted) {
        // The restriction: motion vectors may point outside the picture, and be the longest; no limit on a picture's bytes,
        // nor on a macroblock's bits; and last max_num_reorder_frames.
        writer.bits(0b11, 2);
        writer.number(0);
        writer.number(0);
        writer.number(15);
        writer.number(15);
        writer.number(0);
    }
    writer.number(frameBuffers);  // max_dec_frame_buffering
    writer.bits(1, 1);            // The end; the rest of the byte is zeros
    return writer.bytes();
}

/// Whether the slice @p payload (a NAL unit past its header) is a B slice.
bool isH264BSlice(QByteArrayView payload)
{
    // Its first two numbers take 8 bytes at most.
    const QByteArray bytes = H26xNal::withoutEmulationPrevention(payload.first(std::min<qsizetype>(payload.size(), 12)));
    H26xBitReader reader(bytes);
    (void) reader.number();
    return ((reader.number() % 5) == 1) && !reader.failed();
}

}  // namespace

QByteArray H264FrameOrderHint::follow(QByteArrayView unit)
{
    if (_reordered) {
        return {};
    }
    // The first slice tells for the picture.
    qsizetype start = unit.indexOf(H26xNal::kStartCode);
    while ((start >= 0) && ((start + H26xNal::kStartCode.size()) < unit.size())) {
        const QByteArrayView nal = unit.sliced(start + H26xNal::kStartCode.size());
        if (H26xNal::isSlice(H26xNal::typeOf(static_cast<quint8>(nal.front()), false), false)) {
            _reordered = isH264BSlice(nal.sliced(1));
            break;
        }
        start = unit.indexOf(H26xNal::kStartCode, start + H26xNal::kStartCode.size());
    }
    return _reordered ? QByteArray() : give(unit, _buffers);
}

QByteArray H264FrameOrderHint::give(QByteArrayView unit, FrameBuffers buffers)
{
    QByteArray hinted;
    qsizetype copied = 0;
    qsizetype start = unit.indexOf(H26xNal::kStartCode);
    while (start >= 0) {
        const qsizetype header = start + H26xNal::kStartCode.size();
        if (header >= unit.size()) {
            break;
        }
        const quint32 type = H26xNal::typeOf(static_cast<quint8>(unit[header]), false);
        // Parameter sets come ahead of the slices, which are most of the unit.
        if (H26xNal::isSlice(type, false)) {
            break;
        }
        start = unit.indexOf(H26xNal::kStartCode, header);
        if (type != H26xNal::kH264Sps) {
            continue;
        }
        const qsizetype payload = header + 1;
        const qsizetype end = (start < 0) ? unit.size() : start;
        const std::optional<QByteArray> sps = hintedH264Sps(unit.sliced(payload, end - payload), buffers);
        if (!sps) {
            continue;
        }
        (void) hinted.append(unit.sliced(copied, payload - copied));
        (void) hinted.append(H26xNal::withEmulationPrevention(*sps));
        // The zeros ahead of the next start code: its own first one, and any the stream was padded with.
        copied = end;
        while ((copied > payload) && (unit[copied - 1] == '\0')) {
            --copied;
        }
    }
    if (copied > 0) {
        (void) hinted.append(unit.sliced(copied));
    }
    return hinted;
}
