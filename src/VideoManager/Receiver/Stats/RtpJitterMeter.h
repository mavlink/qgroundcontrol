#pragma once

#include <optional>

#include <QtCore/QtTypes>

/// The interarrival jitter of an RTP stream (RFC 3550, appendix A.8): how unevenly its packets arrive.
///
/// Not thread-safe: the thread the packets arrive on notes them.
class RtpJitterMeter
{
public:
    /// @p clockRate: of the RTP timestamps, in Hz. Nothing is measured without one.
    explicit RtpJitterMeter(int clockRate)
        : _clockRate(clockRate)
    {}

    /// One packet, in arrival order: its header's timestamp, and when it arrived on a monotonic clock.
    void note(quint32 timestamp, qint64 arrivalNs);
    /// The timestamps to come have another origin.
    void startOver() { _lastArrivalNs.reset(); }

    /// Nullopt until two packets with timestamps of one origin arrived.
    std::optional<qint64> jitterNs() const { return _jitterNs; }

private:
    const int _clockRate;
    std::optional<qint64> _lastArrivalNs = std::nullopt;
    quint32 _lastTimestamp = 0;
    std::optional<qint64> _jitterNs = std::nullopt;
};
