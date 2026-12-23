#pragma once

#include <chrono>
#include <cstdint>

#include <QtCore/QByteArrayView>
#include <QtCore/QHash>

/// Keeps corrections from queuing up on slow serial links, where they would arrive stale and hold up commands. A link
/// that is behind skips whole observation epochs, since a rover needs all constellations of one. The small messages
/// that describe the base station skip nothing below MAX_QUEUED: a rover cannot use any observations without them.
class RTCMLinkLimiter
{
public:
    /// The share of a line's rate for corrections; the rest is for commands and other traffic.
    static constexpr int CAPACITY_PERCENT = 80;
    static constexpr int LINE_BITS_PER_BYTE = 10;

    /// Call once for each frame, before admit() for each link.
    void beginFrame(QByteArrayView frame);

    /// Whether to send the frame, which takes @a lineBytes, on @a link. A @a baud of 0 is unlimited.
    [[nodiscard]] bool admit(const void* link, qint32 baud, quint64 lineBytes, std::chrono::milliseconds now);

private:
    using Duration = std::chrono::duration<double, std::milli>;

    /// Of the corrections still queued when an epoch's first observations arrive. Allows for epochs that arrive early
    /// and for station messages just before them.
    static constexpr Duration MAX_LEFTOVER{500};
    /// Bounds an epoch that is too large for the link on its own.
    static constexpr Duration MAX_QUEUED{2000};

    struct Link
    {
        /// When the line has carried the corrections sent so far.
        Duration busyUntil{0};
        bool epochAdmitted = true;
    };

    QHash<const void*, Link> _links;
    /// The epoch time of each observation message in the current epoch, by message ID. Constellations count time
    /// differently, so only the times of one message ID compare.
    QHash<uint16_t, uint32_t> _epochTimes;
    bool _epochStarts = false;
    bool _describesStation = false;
};
