#pragma once

#include <algorithm>
#include <deque>

#include <QtCore/QIODevice>

#include "MonotonicClock.h"

/// Byte streams preserve the producer receipt time across buffering and decoding.
class ReadTimestamp
{
public:
    static quint64 nowUs() { return MonotonicClock::nowUs(); }

    virtual ~ReadTimestamp() = default;
    virtual quint64 lastReadTimestampUs() const = 0;

    /// Provider and fallback timestamps must use the consumer's monotonic clock domain.
    /// A provider's zero timestamp remains unknown; it must not become a fresh receipt.
    static quint64 from(const QIODevice* device, quint64 fallbackTimestampUs = nowUs())
    {
        const auto* timestamped = dynamic_cast<const ReadTimestamp*>(device);
        return timestamped ? timestamped->lastReadTimestampUs() : fallbackTimestampUs;
    }
};

/// Tracks the receipt of each run of bytes in a FIFO. Split reads keep the original receipt.
class ReadTimestampQueue
{
public:
    void record(qint64 available, quint64 receivedAtUs = ReadTimestamp::nowUs())
    {
        if (available > _pending) {
            _runs.push_back({available - _pending, receivedAtUs});
            _pending = available;
        }
    }

    /// Limit a read to a single receipt when several arrivals are waiting.
    qint64 readSize(qint64 maximum) const { return _runs.empty() ? maximum : (std::min) (maximum, _runs.front().size); }

    quint64 consume(qint64 count)
    {
        const quint64 receipt = _runs.empty() ? ReadTimestamp::nowUs() : _runs.front().receivedAtUs;
        while (count > 0 && !_runs.empty()) {
            auto& run = _runs.front();
            const auto taken = (std::min) (count, run.size);
            count -= taken;
            _pending -= taken;
            run.size -= taken;
            if (!run.size) {
                _runs.pop_front();
            }
        }
        return receipt;
    }

    void clear()
    {
        _runs.clear();
        _pending = 0;
    }

private:
    struct Run
    {
        qint64 size;
        quint64 receivedAtUs;
    };
    std::deque<Run> _runs;
    qint64 _pending = 0;
};
