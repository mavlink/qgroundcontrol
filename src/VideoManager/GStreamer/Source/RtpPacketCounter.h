#pragma once

#include <optional>

#include <QtCore/QtTypes>

#include "RtpJitterMeter.h"
#include "RtpSequenceTracker.h"

/// \brief Counts one RTP stream's packets from their headers, for a stream that no jitter buffer counts.
///
/// Lost packets are the sequence numbers missing between the first packet and the highest one, across the 16-bit
/// wraparounds. A packet that arrives late is therefore no longer lost, and one that arrives twice counts once, both
/// as far back as RtpSequenceTracker::kReorderWindow packets. The totals go on across the sequences of a sender that
/// starts over, without the packets lost between them, which nothing tells.
///
/// Not thread-safe: the thread the packets arrive on adds them.
class RtpPacketCounter
{
public:
    /// @p clockRate: of the RTP timestamps, in Hz. Jitter is measured only with one.
    explicit RtpPacketCounter(int clockRate);

    /// One packet, in arrival order: the sequence number, timestamp and SSRC of its header, and when it arrived on a
    /// monotonic clock, if known.
    void add(quint16 sequence, quint32 timestamp, quint32 ssrc, std::optional<qint64> arrivalNs);

    quint64 packetsReceived() const { return _receivedBefore + _received; }

    /// Shrinks when a packet counted as lost arrives late.
    quint64 packetsLost() const { return _lostBefore + _lost; }

    /// The interarrival jitter (RFC 3550 appendix A.8): nullopt until two packets of a sequence had arrival times.
    std::optional<qint64> jitterNs() const { return _jitter.jitterNs(); }

private:
    RtpSequenceTracker _sequence;
    /// Of the current sequence, each sequence number counted once.
    quint64 _received = 0;
    quint64 _lost = 0;
    /// The sequences before the current one.
    quint64 _receivedBefore = 0;
    quint64 _lostBefore = 0;
    RtpJitterMeter _jitter;
};
