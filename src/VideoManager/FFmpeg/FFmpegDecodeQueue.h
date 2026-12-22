#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

#include "FFmpegPointers.h"

/// The video packets an FFmpegStreamSession has read and not decoded yet, so that a decoder that takes its time holds
/// up neither the reading, which would lose packets of a UDP stream, nor the recording.
///
/// A decoder that keeps up leaves it empty. One that doesn't would show the stream later and later: once a packet has
/// waited kMaxDelay, those before the newest keyframe are dropped. After any packet was dropped, decoding goes on at a
/// keyframe, as it starts at one. A decoder that fell behind waits kMaxKeyframeWait for it at most, then goes on without:
/// a picture that is damaged for a while beats one that is frozen until a stream with rare keyframes sends the next.
///
/// Threading: any thread; one pushes and one pops.
class FFmpegDecodeQueue
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    static constexpr std::chrono::milliseconds kMaxDelay{1000};

    struct Entry
    {
        FFmpegPointers::Packet packet;
        TimePoint arrival;
        /// When the packet's frame started to arrive.
        TimePoint frameStart;
        /// A keyframe that doesn't follow on the packet popped before it: the first, or one after dropped packets. Not
        /// another packet after dropped ones, which needs what the decoder has.
        bool afterGap = false;
    };

    /// Queues a reference to @p packet, which arrived at @p arrival; its frame started to at @p frameStart, if that was
    /// earlier.
    void push(const AVPacket& packet, TimePoint arrival, std::optional<TimePoint> frameStart = std::nullopt);
    /// The decoder, which opens for the first packet popped, is ready. Packets that wait for that aren't late: the
    /// pictures that follow need them, and the decoder catches up.
    void noteDecoderOpened();
    /// Drops every packet: the next one queued is a keyframe.
    void drop();
    /// The decoder lost the last packet popped: drops those before the newest keyframe.
    void skipToKeyframe();
    /// The oldest packet, once there is one; nullopt once closed.
    std::optional<Entry> pop();
    /// Packets the decoder didn't get, or couldn't take, because it fell behind: not those before the first keyframe,
    /// nor those of drop().
    std::uint64_t skipped() const;
    /// Ends pop(), and takes no more packets.
    void close();

private:
    /// Under _mutex: drops the packets before the newest keyframe among those from index @p first on; without one
    /// there all of them, and those that arrive before the next, for kMaxKeyframeWait.
    void _dropToKeyframe(std::size_t first);

    mutable std::mutex _mutex;
    std::condition_variable _wake;
    std::deque<Entry> _entries;
    std::uint64_t _skipped = 0;
    bool _awaitingKeyframe = true;
    /// _awaitingKeyframe because the decoder fell behind.
    bool _behind = false;
    /// The arrival of the first packet dropped since then for not being a keyframe.
    std::optional<TimePoint> _waitingSince;
    TimePoint _newestArrival;
    /// The newest arrival as the decoder had opened; nullopt until then.
    std::optional<TimePoint> _openedAt;
    bool _closed = false;
};
