#include "RtpPacketCounter.h"

RtpPacketCounter::RtpPacketCounter(int clockRate)
    : _sequence(clockRate)
    , _jitter(clockRate)
{}

void RtpPacketCounter::add(quint16 sequence, quint32 timestamp, quint32 ssrc, std::optional<qint64> arrivalNs)
{
    using Place = RtpSequenceTracker::Place;

    switch (_sequence.place(sequence, timestamp, ssrc)) {
    case Place::Repeated:
    case Place::Astray:
        return;
    case Place::StartsOver:
        _receivedBefore += _received;
        _lostBefore += _lost;
        // The packet that was astray.
        _received = 1;
        // Its timestamps have an origin of their own.
        _jitter.startOver();
        break;
    case Place::InSequence:
        break;
    }
    ++_received;
    // Never negative: every packet counted is one of these sequence numbers, counted once.
    _lost = static_cast<quint64>(_sequence.highest() - _sequence.first() + 1) - _received;
    if (arrivalNs) {
        _jitter.note(timestamp, *arrivalNs);
    }
}
