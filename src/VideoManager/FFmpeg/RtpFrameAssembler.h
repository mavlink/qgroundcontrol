#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>
#include <QtCore/QtTypes>

#include "RtpJitterMeter.h"
#include "RtpSequenceTracker.h"

/// Puts the frames of an H.264 (RFC 6184) or H.265 (RFC 7798) RTP stream together, each as soon as its last packet is
/// there. FFmpeg's own RTP demuxer leaves that to its parser, which knows that a frame is complete only when the next
/// one starts: it gives each a frame's time late.
///
/// The marker bit tells a frame's last packet. Senders get it wrong, so it is heeded only once kMarkedFrames frames in a
/// row ended with it, and never again after it was missing or set within a frame. Without it, a frame ends as the next
/// one starts: with another timestamp, or a NAL unit that only starts a frame.
///
/// Packets that arrive out of order are put in order: a missing one is waited for as long as the constructor says. Of a
/// frame that lost packets, what the decoder can use is given out: a NAL unit cut short keeps the part ahead of the gap.
/// A sender that starts over is followed from its second packet on, as RtpSequenceTracker has it, with the first.
///
/// Threading: none of its own.
class RtpFrameAssembler
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    /// The dynamic payload type of the udp:// and udp265:// streams; packets of another are skipped.
    static constexpr int kPayloadType = 96;
    static constexpr int kClockRate = 90000;
    static constexpr int kMarkedFrames = 10;

    struct Frame
    {
        /// The access unit, as a byte-stream.
        QByteArray data;
        /// In units of kClockRate; the stream's first is 0.
        qint64 timestamp = 0;
        /// When its first packet arrived.
        TimePoint start;
    };

    RtpFrameAssembler(bool h265, std::chrono::milliseconds reorderWait);

    /// Takes @p datagram, which arrived at @p arrival.
    void push(QByteArrayView datagram, TimePoint arrival);
    /// Goes on without the packets that have been waited for long enough by @p now.
    void giveUpWaiting(TimePoint now);
    /// When to call giveUpWaiting(); nullopt while nothing is waited for.
    std::optional<TimePoint> deadline() const;
    /// The next complete frame.
    std::optional<Frame> takeFrame();

    /// Since the stream started: the packets taken, and those missing between them, which never came or came too late.
    quint64 packetsReceived() const { return _packetsReceived; }

    quint64 packetsLost() const { return _packetsLost; }

    std::optional<qint64> jitterNs() const { return _jitter.jitterNs(); }

private:
    struct Packet
    {
        quint32 timestamp = 0;
        bool marker = false;
        QByteArray payload;
        TimePoint arrival;
    };

    /// Takes @p packet now, or holds it while one ahead of it is waited for.
    void _add(qint64 sequence, Packet packet);
    /// Takes the held packets that follow the last one taken.
    void _takeHeld();
    void _take(qint64 sequence, const Packet& packet);
    void _unpack(QByteArrayView payload, bool afterGap);
    void _appendFragment(QByteArrayView header, quint8 fragmentHeader, QByteArrayView fragment, bool afterGap);
    void _appendNalUnit(QByteArrayView header, QByteArrayView rest);
    /// @p payload starts with a NAL unit that comes after a frame's last slice only as the next frame starts.
    bool _startsFrame(QByteArrayView payload) const;
    void _noteFrameEnd(bool marked, bool frameEnded);
    void _finishFrame();
    /// The sender started over: nothing that comes follows on what came.
    void _startOver();

    const bool _h265;
    const std::chrono::milliseconds _reorderWait;
    RtpSequenceTracker _sequence{kClockRate};
    /// The last packet that was astray: the first one of a sender that started over, if the next goes on from it.
    Packet _astray;
    /// Of the last packet taken, as _sequence extends it.
    std::optional<qint64> _lastSequence;
    std::optional<quint32> _lastTimestamp;
    bool _lastMarked = false;
    /// Packets that arrived ahead of a missing one, by sequence number.
    std::map<qint64, Packet> _held;
    qint64 _timestamp = 0;
    quint64 _packetsReceived = 0;
    quint64 _packetsLost = 0;
    RtpJitterMeter _jitter{kClockRate};

    Frame _frame;
    /// The packets since the last frame started had a slice.
    bool _sliceSeen = false;
    /// The last NAL unit of _frame is a fragmented one that isn't complete.
    bool _fragmentOpen = false;
    int _markedFrames = 0;
    bool _markersWrong = false;
    std::deque<Frame> _complete;
};
