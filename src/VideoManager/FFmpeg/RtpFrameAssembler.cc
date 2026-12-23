#include "RtpFrameAssembler.h"

#include <algorithm>
#include <cstddef>
#include <utility>

#include <QtCore/QtEndian>

#include "H26xNal.h"

namespace {

constexpr qsizetype kRtpHeaderBytes = 12;
/// A step of the sequence numbers beyond these is a sender that started over (RFC 3550, appendix A.1).
constexpr int kMaxRtpDropout = 3000;
constexpr int kMaxRtpMisorder = 100;
/// More packets than arrive while one is waited for, unless it never comes.
constexpr std::size_t kMaxHeldRtpPackets = 4096;
/// Beyond any frame: what grows larger is no video.
constexpr qsizetype kMaxRtpFrameBytes = qsizetype{32} * 1024 * 1024;

constexpr QByteArrayView kFrameStartCode("\0\0\0\1", 4);

// Payload structures (RFC 6184 table 1, RFC 7798 section 4.4); lower types are NAL units.
constexpr quint32 kH264SingleLast = 23;
constexpr quint32 kH264StapA = 24;
constexpr quint32 kH264FuA = 28;
constexpr quint32 kH265SingleLast = 47;
constexpr quint32 kH265Aggregation = 48;
constexpr quint32 kH265Fragment = 49;

constexpr quint8 kFragmentStart = 0x80;
constexpr quint8 kFragmentEnd = 0x40;

/// An RTP packet of the payload type.
struct RtpDatagram
{
    quint16 sequence = 0;
    quint32 timestamp = 0;
    quint32 source = 0;
    bool marker = false;
    QByteArrayView payload;
};

std::optional<RtpDatagram> parseRtpDatagram(QByteArrayView datagram)
{
    if (datagram.size() < kRtpHeaderBytes) {
        return std::nullopt;
    }
    const auto byte = [&datagram](qsizetype index) { return static_cast<quint8>(datagram.at(index)); };
    if (((byte(0) >> 6) != 2) || ((byte(1) & 0x7F) != RtpFrameAssembler::kPayloadType)) {
        return std::nullopt;
    }
    qsizetype start = kRtpHeaderBytes + (qsizetype{4} * (byte(0) & 0x0F));
    if ((byte(0) & 0x10) != 0) {
        if (datagram.size() < (start + 4)) {
            return std::nullopt;
        }
        start += 4 + (4 * qsizetype{qFromBigEndian<quint16>(datagram.data() + start + 2)});
    }
    const qsizetype padding = ((byte(0) & 0x20) != 0) ? byte(datagram.size() - 1) : 0;
    const qsizetype size = datagram.size() - start - padding;
    if (size < 0) {
        return std::nullopt;
    }
    return RtpDatagram{.sequence = qFromBigEndian<quint16>(datagram.data() + 2),
                       .timestamp = qFromBigEndian<quint32>(datagram.data() + 4),
                       .source = qFromBigEndian<quint32>(datagram.data() + 8),
                       .marker = (byte(1) & 0x80) != 0,
                       .payload = datagram.sliced(start, size)};
}

/// Calls @p visitor for each NAL unit of an aggregation packet, whose header was taken off @p units.
template <typename Visitor>
void forEachAggregated(QByteArrayView units, Visitor&& visitor)
{
    while (units.size() > 2) {
        const qsizetype size = qFromBigEndian<quint16>(units.data());
        units = units.sliced(2);
        if (size > units.size()) {
            return;
        }
        visitor(units.first(size));
        units = units.sliced(size);
    }
}

}  // namespace

RtpFrameAssembler::RtpFrameAssembler(bool h265, std::chrono::milliseconds reorderWait)
    : _h265(h265)
    , _reorderWait(reorderWait)
{}

void RtpFrameAssembler::push(QByteArrayView datagram, TimePoint arrival)
{
    const std::optional<RtpDatagram> rtp = parseRtpDatagram(datagram);
    if (!rtp) {
        return;
    }
    if (_source && (*_source != rtp->source)) {
        _startOver();
    }
    _source = rtp->source;

    int step = 1;
    if (_lastSequence) {
        step = static_cast<qint16>(static_cast<quint16>(rtp->sequence - static_cast<quint16>(*_lastSequence)));
        if ((step > kMaxRtpDropout) || (step < -kMaxRtpMisorder)) {
            _startOver();
            step = 1;
        } else if (step <= 0) {
            // A duplicate, or too late: its frame went on without it.
            return;
        }
    }
    const qint64 sequence = _lastSequence ? (*_lastSequence + step) : rtp->sequence;
    if (_held.contains(sequence)) {
        return;
    }
    _jitter.note(rtp->timestamp, std::chrono::nanoseconds(arrival.time_since_epoch()).count());
    Packet packet{.timestamp = rtp->timestamp, .marker = rtp->marker, .payload = rtp->payload.toByteArray(), .arrival = arrival};
    if ((step > 1) && (_reorderWait > std::chrono::milliseconds::zero())) {
        (void) _held.try_emplace(sequence, std::move(packet));
        if (_held.size() > kMaxHeldRtpPackets) {
            _take(_held.begin()->first, _held.begin()->second);
            (void) _held.erase(_held.begin());
            _takeHeld();
        }
        return;
    }
    _take(sequence, packet);
    _takeHeld();
}

std::optional<RtpFrameAssembler::TimePoint> RtpFrameAssembler::deadline() const
{
    if (_held.empty()) {
        return std::nullopt;
    }
    const auto oldest = std::ranges::min_element(_held, {}, [](const auto& held) { return held.second.arrival; });
    return oldest->second.arrival + _reorderWait;
}

void RtpFrameAssembler::giveUpWaiting(TimePoint now)
{
    for (std::optional<TimePoint> due = deadline(); due && (*due <= now); due = deadline()) {
        const auto first = _held.begin();
        _take(first->first, first->second);
        (void) _held.erase(first);
        _takeHeld();
    }
}

std::optional<RtpFrameAssembler::Frame> RtpFrameAssembler::takeFrame()
{
    if (_complete.empty()) {
        return std::nullopt;
    }
    Frame frame = std::move(_complete.front());
    _complete.pop_front();
    return frame;
}

void RtpFrameAssembler::_takeHeld()
{
    while (!_held.empty() && _lastSequence && (_held.begin()->first == (*_lastSequence + 1))) {
        const auto first = _held.begin();
        _take(first->first, first->second);
        (void) _held.erase(first);
    }
}

void RtpFrameAssembler::_take(qint64 sequence, const Packet& packet)
{
    const bool follows = _lastSequence && (sequence == (*_lastSequence + 1));
    const bool sameTimestamp = _lastTimestamp && (packet.timestamp == *_lastTimestamp);
    // Parameter sets sent under a timestamp of their own go with the frame that comes after them.
    const bool frameEnded = _sliceSeen && (!sameTimestamp || _startsFrame(packet.payload));
    if (follows && _sliceSeen) {
        _noteFrameEnd(_lastMarked, frameEnded);
    }
    if (frameEnded) {
        _finishFrame();
        _sliceSeen = false;
    }
    if (_lastTimestamp) {
        _timestamp += static_cast<qint32>(packet.timestamp - *_lastTimestamp);
    }
    ++_packetsReceived;
    if (_lastSequence) {
        _packetsLost += static_cast<quint64>(sequence - *_lastSequence - 1);
    }
    _lastSequence = sequence;
    _lastTimestamp = packet.timestamp;
    _lastMarked = packet.marker;

    if (_frame.data.isEmpty()) {
        _frame.start = packet.arrival;
    }
    _frame.timestamp = _timestamp;
    _unpack(packet.payload, !follows);
    if (_frame.data.size() > kMaxRtpFrameBytes) {
        _frame = {};
        _fragmentOpen = false;
    }
    if (packet.marker && _sliceSeen && !_markersWrong && (_markedFrames >= kMarkedFrames)) {
        _finishFrame();
    }
}

void RtpFrameAssembler::_noteFrameEnd(bool marked, bool frameEnded)
{
    if (marked != frameEnded) {
        _markersWrong = true;
    } else if (marked) {
        _markedFrames = std::min(_markedFrames + 1, kMarkedFrames);
    }
}

void RtpFrameAssembler::_unpack(QByteArrayView payload, bool afterGap)
{
    const qsizetype headerBytes = _h265 ? 2 : 1;
    if (payload.size() <= headerBytes) {
        return;
    }
    const QByteArrayView header = payload.first(headerBytes);
    const QByteArrayView rest = payload.sliced(headerBytes);
    const quint32 type = H26xNal::typeOf(static_cast<quint8>(header.front()), _h265);
    if (type == (_h265 ? kH265Fragment : kH264FuA)) {
        _appendFragment(header, static_cast<quint8>(rest.front()), rest.sliced(1), afterGap);
        return;
    }
    _fragmentOpen = false;
    if (type == (_h265 ? kH265Aggregation : kH264StapA)) {
        forEachAggregated(rest, [this, headerBytes](QByteArrayView unit) {
            if (unit.size() >= headerBytes) {
                _appendNalUnit(unit.first(headerBytes), unit.sliced(headerBytes));
            }
        });
    } else if (type <= (_h265 ? kH265SingleLast : kH264SingleLast)) {
        _appendNalUnit(header, rest);
    }
}

void RtpFrameAssembler::_appendFragment(QByteArrayView header, quint8 fragmentHeader, QByteArrayView fragment, bool afterGap)
{
    if ((fragmentHeader & kFragmentStart) != 0) {
        // The NAL unit's own header, whose type the fragment header has.
        QByteArray unitHeader = header.toByteArray();
        const auto first = static_cast<quint8>(header.front());
        unitHeader[0] = static_cast<char>(_h265 ? ((first & 0x81) | ((fragmentHeader & 0x3F) << 1)) : ((first & 0xE0) | (fragmentHeader & 0x1F)));
        _appendNalUnit(unitHeader, fragment);
        _fragmentOpen = true;
    } else if (_fragmentOpen && !afterGap) {
        (void) _frame.data.append(fragment);
    } else {
        // Without what came before it, it is no NAL unit.
        _fragmentOpen = false;
    }
    if ((fragmentHeader & kFragmentEnd) != 0) {
        _fragmentOpen = false;
    }
}

void RtpFrameAssembler::_appendNalUnit(QByteArrayView header, QByteArrayView rest)
{
    (void) _frame.data.append(kFrameStartCode).append(header).append(rest);
    _sliceSeen = _sliceSeen || H26xNal::isSlice(H26xNal::typeOf(static_cast<quint8>(header.front()), _h265), _h265);
}

bool RtpFrameAssembler::_startsFrame(QByteArrayView payload) const
{
    const qsizetype headerBytes = _h265 ? 2 : 1;
    if (payload.size() <= headerBytes) {
        return false;
    }
    quint32 type = H26xNal::typeOf(static_cast<quint8>(payload.front()), _h265);
    qsizetype body = headerBytes;
    if (type == (_h265 ? kH265Fragment : kH264FuA)) {
        const auto fragmentHeader = static_cast<quint8>(payload.at(headerBytes));
        if ((fragmentHeader & kFragmentStart) == 0) {
            return false;
        }
        type = fragmentHeader & (_h265 ? 0x3FU : 0x1FU);
        body += 1;
    } else if (type == (_h265 ? kH265Aggregation : kH264StapA)) {
        // Past the first unit's size, to its header.
        body += 2;
        if (payload.size() <= body) {
            return false;
        }
        type = H26xNal::typeOf(static_cast<quint8>(payload.at(body)), _h265);
        body += headerBytes;
    }
    if (H26xNal::isSlice(type, _h265)) {
        // first_mb_in_slice is 0, or first_slice_segment_in_pic_flag set: one bit, 1, in either.
        return (payload.size() > body) && ((static_cast<quint8>(payload.at(body)) & 0x80) != 0);
    }
    return _h265 ? (((type >= H26xNal::kH265Vps) && (type <= H26xNal::kH265Delimiter)) || (type == H26xNal::kH265PrefixSei))
                 : ((type >= H26xNal::kH264Sei) && (type <= H26xNal::kH264Delimiter));
}

void RtpFrameAssembler::_finishFrame()
{
    if (!_frame.data.isEmpty()) {
        _complete.push_back(std::exchange(_frame, {}));
    }
    _fragmentOpen = false;
}

void RtpFrameAssembler::_startOver()
{
    // What is held came before.
    for (const auto& [sequence, packet] : std::exchange(_held, {})) {
        _take(sequence, packet);
    }
    if (_sliceSeen) {
        _finishFrame();
    }
    _frame = {};
    _sliceSeen = false;
    _fragmentOpen = false;
    _lastSequence.reset();
    _jitter.startOver();
    _lastMarked = false;
    _markedFrames = 0;
    _markersWrong = false;
}
