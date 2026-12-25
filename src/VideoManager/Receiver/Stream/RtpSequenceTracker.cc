#include "RtpSequenceTracker.h"

#include <algorithm>
#include <cstddef>

namespace {

/// How far @p sequence is ahead of @p reference, negative when behind, across the 16-bit wraparound.
constexpr int rtpSequencesAhead(quint16 sequence, quint16 reference)
{
    return static_cast<qint16>(static_cast<quint16>(sequence - reference));
}

}  // namespace

RtpSequenceTracker::Place RtpSequenceTracker::place(quint16 sequence, quint32 timestamp, quint32 ssrc)
{
    if (!_ssrc) {
        _startSequence(sequence, ssrc);
        _notePacketRate(timestamp);
        return Place::InSequence;
    }

    const qint64 maxDropout = _maxDropout();
    Place place = Place::InSequence;
    int ahead = rtpSequencesAhead(sequence, static_cast<quint16>(_highest));
    if ((ssrc != *_ssrc) || (ahead >= maxDropout) || (ahead <= -kReorderWindow)) {
        // RFC 3550 starts over only with the very next sequence number, which a sender that restarted into a lossy
        // link may never show.
        const int afterRestart = (_restart && (_restart->ssrc == ssrc)) ? rtpSequencesAhead(sequence, _restart->sequence) : 0;
        if ((afterRestart <= 0) || (afterRestart >= maxDropout)) {
            _restart = Restart{.ssrc = ssrc, .sequence = sequence};
            return Place::Astray;
        }
        _startSequence(_restart->sequence, ssrc);
        ahead = afterRestart;
        place = Place::StartsOver;
    }
    _restart.reset();

    if (ahead > 0) {
        _seen <<= static_cast<std::size_t>(ahead);
        _seen.set(0);
        _highest += ahead;
        _last = _highest;
    } else {
        const auto behind = static_cast<std::size_t>(-ahead);
        if (_seen.test(behind) || ((_highest + ahead) < _first)) {
            return Place::Repeated;
        }
        _seen.set(behind);
        _last = _highest + ahead;
    }
    _notePacketRate(timestamp);
    return place;
}

void RtpSequenceTracker::_startSequence(quint16 sequence, quint32 ssrc)
{
    _ssrc = ssrc;
    _first = sequence;
    _highest = sequence;
    _last = sequence;
    _seen.reset();
    _seen.set(0);
    // Its timestamps have an origin of their own.
    _rateSeq.reset();
}

qint64 RtpSequenceTracker::_maxDropout() const
{
    return (_packetRate > 0) ? std::max<qint64>(_packetRate * kMaxDropoutSeconds, kMinDropout) : kDefaultMaxDropout;
}

void RtpSequenceTracker::_notePacketRate(quint32 timestamp)
{
    if (_clockRate <= 0) {
        return;
    }
    if (!_rateSeq) {
        _rateSeq = _highest;
        _rateTimestamp = timestamp;
        return;
    }
    // Over a second of the sender's time at least: the packets of a frame share a timestamp. Negative for a packet
    // sent before the one the measurement started at.
    const qint64 ticks = static_cast<qint32>(timestamp - _rateTimestamp);
    if (ticks < _clockRate) {
        return;
    }
    const qint64 rate = (_highest - *_rateSeq) * _clockRate / ticks;
    // A rate that fell lowers the limit only gradually: the sender may be back at the higher one when packets are
    // lost.
    _packetRate = (rate >= _packetRate) ? rate : ((3 * _packetRate) + rate) / 4;
    _rateSeq = _highest;
    _rateTimestamp = timestamp;
}
