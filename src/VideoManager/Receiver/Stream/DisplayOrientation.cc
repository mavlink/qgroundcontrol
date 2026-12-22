#include "DisplayOrientation.h"

#include <QtCore/QByteArray>

#include "H26xNal.h"

namespace {

// SEI payload type (H.264 and H.265, annex D).
constexpr int kSeiDisplayOrientation = 47;

constexpr QByteArrayView kStartCode("\0\0\1", 3);

/// Takes the next NAL unit off @p unit; empty at its end. One of a byte-stream reaches to the end of @p unit.
QByteArrayView takeNal(QByteArrayView& unit, int lengthSize)
{
    if (lengthSize == 0) {
        const qsizetype start = unit.indexOf(kStartCode);
        unit = (start < 0) ? QByteArrayView() : unit.sliced(start + kStartCode.size());
        return unit;
    }
    if (unit.size() < lengthSize) {
        return {};
    }
    quint32 length = 0;
    for (const char byte : unit.first(lengthSize)) {
        length = (length << 8) | static_cast<quint8>(byte);
    }
    unit = unit.sliced(lengthSize);
    if (length > static_cast<quint64>(unit.size())) {
        return {};
    }
    const QByteArrayView nal = unit.first(length);
    unit = unit.sliced(length);
    return nal;
}

/// What a display_orientation() @p payload tells; nullopt when it is cut short.
std::optional<DisplayOrientation> readOrientation(QByteArrayView payload)
{
    // From the first bit: cancel, flip left to right, flip top to bottom, then the counterclockwise turn that follows
    // the flips, in 1/65536 of a full one.
    if (!payload.isEmpty() && ((payload.front() & 0x80) != 0)) {
        return DisplayOrientation{};
    }
    if (payload.size() < 3) {
        return std::nullopt;
    }
    const quint32 bits =
        (static_cast<quint32>(static_cast<quint8>(payload[0])) << 16) | (static_cast<quint32>(static_cast<quint8>(payload[1])) << 8) | static_cast<quint8>(payload[2]);
    const bool leftToRight = (bits & (1U << 22)) != 0;
    const bool topToBottom = (bits & (1U << 21)) != 0;
    const quint32 counterclockwise = (bits >> 5) & 0xFFFFU;

    // Told by quarters. A flip top to bottom is one left to right and half a turn.
    const quint32 quarters = (counterclockwise + 0x2000U) >> 14;
    const quint32 clockwise = (8U - quarters + (topToBottom ? 2U : 0U)) % 4U;
    return DisplayOrientation{.mirrored = (leftToRight != topToBottom), .clockwiseQuarters = static_cast<int>(clockwise)};
}

/// What the display orientation message among the SEI @p messages (a NAL unit past its header) tells; nullopt without.
std::optional<DisplayOrientation> findOrientation(QByteArrayView messages)
{
    // Without the bytes that keep start codes out of the payload.
    QByteArray bytes = messages.toByteArray();
    for (qsizetype i = 0; (i = bytes.indexOf(QByteArrayView("\0\0\3", 3), i)) >= 0; i += 2) {
        (void) bytes.remove(i + 2, 1);
    }

    QByteArrayView rest(bytes);
    // A type or size: 255 for each leading 0xFF byte, plus the byte after them.
    const auto takeNumber = [&rest]() {
        qsizetype number = 0;
        while (!rest.isEmpty()) {
            const quint8 byte = static_cast<quint8>(rest.front());
            rest = rest.sliced(1);
            number += byte;
            if (byte != 0xFF) {
                return number;
            }
        }
        return qsizetype(-1);
    };
    while (true) {
        const qsizetype type = takeNumber();
        const qsizetype size = takeNumber();
        if ((size < 0) || (size > rest.size())) {
            return std::nullopt;
        }
        if (type == kSeiDisplayOrientation) {
            return readOrientation(rest.first(size));
        }
        rest = rest.sliced(size);
    }
}

/// What an access unit tells ahead of its picture.
struct AccessUnitStart
{
    /// Nullopt without a display orientation message.
    std::optional<DisplayOrientation> orientation;
    /// The picture starts a sequence, which ends what an earlier message told.
    bool sequenceStart = false;
};

AccessUnitStart readAccessUnitStart(QByteArrayView unit, const H26xLayout& layout)
{
    const qsizetype headerSize = layout.h265 ? 2 : 1;
    AccessUnitStart start;
    while (true) {
        const QByteArrayView nal = takeNal(unit, layout.lengthSize);
        if (nal.size() <= headerSize) {
            return start;
        }
        const quint32 type = H26xNal::typeOf(static_cast<quint8>(nal.front()), layout.h265);
        if (H26xNal::isSlice(type, layout.h265)) {
            start.sequenceStart = layout.h265 ? ((type >= H26xNal::kH265SequenceStartFirst) && (type <= H26xNal::kH265SequenceStartLast)) : (type == H26xNal::kH264SliceIdr);
            return start;
        }
        if (type == (layout.h265 ? H26xNal::kH265PrefixSei : H26xNal::kH264Sei)) {
            QByteArrayView messages = nal.sliced(headerSize);
            if (const qsizetype end = (layout.lengthSize == 0) ? messages.indexOf(kStartCode) : -1; end >= 0) {
                messages = messages.first(end);
            }
            if (const std::optional<DisplayOrientation> orientation = findOrientation(messages)) {
                start.orientation = orientation;
            }
        }
    }
}

}  // namespace

std::optional<H26xLayout> H26xLayout::of(QByteArrayView configuration, bool h265)
{
    // lengthSizeMinusOne of the record (ISO/IEC 14496-15).
    const qsizetype index = h265 ? 21 : 4;
    if (configuration.size() <= index) {
        return std::nullopt;
    }
    return H26xLayout{.h265 = h265, .lengthSize = (configuration.at(index) & 3) + 1};
}

std::optional<DisplayOrientation> DisplayOrientationTracker::follow(QByteArrayView unit, const H26xLayout& layout)
{
    const AccessUnitStart start = readAccessUnitStart(unit, layout);
    if (start.orientation) {
        _current = start.orientation;
    } else if (_current && start.sequenceStart) {
        _current = DisplayOrientation{};
    }
    return _current;
}
