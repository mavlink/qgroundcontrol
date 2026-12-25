#pragma once

#include <bitset>
#include <cstdint>
#include <optional>

#include <QtCore/QtTypes>

/// \brief Places the packets of one RTP stream in its sequence by their headers, as RFC 3550 (appendix A.1) has a
/// receiver do.
///
/// A sender that starts over begins a new sequence: with another SSRC, or with sequence numbers too far from the last
/// ones to be loss or reordering. Either way it starts with the second packet that goes on from the first, so a single
/// stray packet changes nothing.
///
/// How far ahead is too far for loss follows the sender's packet rate, measured from the RTP timestamps: what it sends
/// in kMaxDropoutSeconds, as rtpbin does (its "max-dropout-time").
///
/// Not thread-safe: the thread the packets arrive on places them.
class RtpSequenceTracker
{
public:
    /// A packet this far ahead of the highest sequence number, or further, isn't the next one after a loss (RFC 3550's
    /// MAX_DROPOUT), while the packet rate isn't known: before a second of the stream, and without a clock rate.
    static constexpr int kDefaultMaxDropout = 3000;
    /// With a packet rate, that is as many packets as the sender sends in this time, but kMinDropout at least. A
    /// receiver gives up on a stream that is silent for a few seconds, well before this.
    static constexpr int kMaxDropoutSeconds = 10;
    static constexpr int kMinDropout = 30;
    /// A packet less than this far behind the highest sequence number is a late one or a duplicate, which the packets
    /// seen there tell apart. RFC 3550's MAX_MISORDER, 100, is for audio's tens of packets a second, where video sends
    /// hundreds to thousands.
    static constexpr int kReorderWindow = 1024;

    enum class Place : uint8_t
    {
        InSequence,  ///< The next one, one after a loss, or a late one.
        Repeated,    ///< A duplicate, or from before the sequence.
        Astray,      ///< Too far from the sequence or of another sender: strayed in, or the first of a sender that started over.
        StartsOver,  ///< Goes on from the packet before it, which was Astray: the sequence is a new one, from that packet on.
    };

    /// @p clockRate: of the RTP timestamps, in Hz.
    explicit RtpSequenceTracker(int clockRate)
        : _clockRate(clockRate)
    {}

    /// One packet, in arrival order: the sequence number, timestamp and SSRC of its header.
    Place place(quint16 sequence, quint32 timestamp, quint32 ssrc);

    /// The first and the highest sequence number of the sequence, and that of the last packet placed in it, all
    /// extended by the wraparounds since the first.
    qint64 first() const { return _first; }

    qint64 highest() const { return _highest; }

    qint64 last() const { return _last; }

private:
    void _startSequence(quint16 sequence, quint32 ssrc);
    qint64 _maxDropout() const;
    void _notePacketRate(quint32 timestamp);

    const int _clockRate;
    /// The sender of the current sequence; nullopt before the first packet.
    std::optional<quint32> _ssrc;
    qint64 _first = 0;
    qint64 _highest = 0;
    qint64 _last = 0;
    /// Bit n: the packet n sequence numbers behind _highest arrived.
    std::bitset<kReorderWindow> _seen;

    struct Restart
    {
        quint32 ssrc;
        quint16 sequence;
    };

    /// The last packet, if it was Astray: where a new sequence starts if the next packet goes on from it.
    std::optional<Restart> _restart;
    /// The sender's packets per second, lost ones included; 0 until measured.
    qint64 _packetRate = 0;
    /// Where the current measurement of the packet rate started: _highest then, and that packet's timestamp.
    std::optional<qint64> _rateSeq;
    quint32 _rateTimestamp = 0;
};
