#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include <QtCore/QByteArrayView>
#include <QtCore/QHash>

/// Keeps corrections from queuing up on slow links, where they would arrive stale and hold up commands. A link that is
/// behind, by its line rate or by what it reports, skips whole observation epochs, since a rover needs all
/// constellations of one. The small messages that describe the base station skip nothing below MAX_QUEUED: a rover
/// cannot use any observations without them.
class RTCMLinkLimiter
{
public:
    /// The share of a line's rate for corrections; the rest is for commands and other traffic.
    static constexpr int CAPACITY_PERCENT = 80;
    static constexpr int LINE_BITS_PER_BYTE = 10;

    struct Load
    {
        /// The serial line's rate; 0 for links without one, including direct USB, which ignores the setting.
        qint32 baud = 0;
        /// Data of any kind that the link could not send yet.
        qint64 bytesToWrite = 0;
        /// The percentage of a telemetry radio's transmit buffer that is free, where the radio reports it.
        std::optional<int> radioFreeBuffer{};
    };

    /// Call once for each frame, before admit() for each link.
    void beginFrame(QByteArrayView frame);

    /// Whether to send the frame, which takes @a lineBytes, on @a link.
    [[nodiscard]] bool admit(const void* link, const Load& load, quint64 lineBytes, std::chrono::milliseconds now);

    /// Whether @a link has reported being behind at repeated epochs, most recently within CONGESTION_WINDOW.
    [[nodiscard]] bool congested(const void* link, std::chrono::milliseconds now) const;

    static constexpr std::chrono::seconds CONGESTION_WINDOW{10};

private:
    using Duration = std::chrono::duration<double, std::milli>;

    /// Of the corrections still queued when an epoch's first observations arrive. Allows for epochs that arrive early
    /// and for station messages just before them.
    static constexpr Duration MAX_LEFTOVER{500};
    /// Bounds an epoch that is too large for the link on its own.
    static constexpr Duration MAX_QUEUED{2000};
    /// Converts the queue of a link without a line rate to time.
    static constexpr double ASSUMED_BYTES_PER_SECOND = 4096;
    /// ArduPilot slows its telemetry the most below this. A radio reports about once a second, so its buffer can be
    /// half full right after an epoch that it sends in time.
    static constexpr int MIN_RADIO_FREE_BUFFER = 20;

    struct Link
    {
        /// When the line has carried the corrections sent so far.
        Duration busyUntil{0};
        bool epochAdmitted = true;
        /// Successive epochs, each within CONGESTION_WINDOW of the last, at which the link reported being behind.
        int congestedEpochs = 0;
        std::chrono::milliseconds congestedAt{0};
    };

    QHash<const void*, Link> _links;
    /// The epoch time of each observation message in the current epoch, by message ID. Constellations count time
    /// differently, so only the times of one message ID compare.
    QHash<uint16_t, uint32_t> _epochTimes;
    bool _epochStarts = false;
    bool _describesStation = false;
};
