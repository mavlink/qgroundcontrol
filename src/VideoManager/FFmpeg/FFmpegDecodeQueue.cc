#include "FFmpegDecodeQueue.h"

#include <algorithm>
#include <utility>

#include "FFmpegVideoReceiver.h"
#include "QGCLoggingCategory.h"
#include "VideoDecoderOptions.h"

extern "C" {
#include <libavcodec/packet.h>
}

namespace {

bool isKeyframe(const AVPacket& packet)
{
    return (packet.flags & AV_PKT_FLAG_KEY) != 0;
}

}  // namespace

void FFmpegDecodeQueue::push(const AVPacket& packet, TimePoint arrival, std::optional<TimePoint> frameStart)
{
    {
        const std::lock_guard<std::mutex> lock(_mutex);
        if (_closed) {
            return;
        }
        _newestArrival = arrival;
        if (!_entries.empty() && _openedAt && ((arrival - std::max(_entries.front().arrival, *_openedAt)) > kMaxDelay)) {
            qCDebug(FFmpegVideoReceiverLog) << "Decoding can't keep up: packets dropped up to a keyframe";
            // Not to the oldest packet, whose wait this ends.
            _dropToKeyframe(1);
        }
        if (_awaitingKeyframe && !isKeyframe(packet)) {
            if (!_behind) {
                return;
            }
            if (!_waitingSince) {
                _waitingSince = arrival;
            }
            if ((arrival - *_waitingSince) < kMaxKeyframeWait) {
                ++_skipped;
                return;
            }
            qCDebug(FFmpegVideoReceiverLog) << "No keyframe within" << kMaxKeyframeWait.count() << "ms: decoding goes on without one";
        }
        FFmpegPointers::Packet reference(av_packet_clone(&packet));
        if (!reference) {
            _awaitingKeyframe = true;
            return;
        }
        const bool afterGap = std::exchange(_awaitingKeyframe, false) && isKeyframe(packet);
        _entries.push_back(Entry{.packet = std::move(reference), .arrival = arrival, .frameStart = frameStart.value_or(arrival), .afterGap = afterGap});
        _behind = false;
        _waitingSince.reset();
    }
    _wake.notify_one();
}

void FFmpegDecodeQueue::noteDecoderOpened()
{
    const std::lock_guard<std::mutex> lock(_mutex);
    _openedAt = _newestArrival;
}

void FFmpegDecodeQueue::drop()
{
    const std::lock_guard<std::mutex> lock(_mutex);
    _entries.clear();
    _awaitingKeyframe = true;
    _behind = false;
    _waitingSince.reset();
}

void FFmpegDecodeQueue::skipToKeyframe()
{
    const std::lock_guard<std::mutex> lock(_mutex);
    ++_skipped;
    _dropToKeyframe(0);
}

std::uint64_t FFmpegDecodeQueue::skipped() const
{
    const std::lock_guard<std::mutex> lock(_mutex);
    return _skipped;
}

std::optional<FFmpegDecodeQueue::Entry> FFmpegDecodeQueue::pop()
{
    std::unique_lock<std::mutex> lock(_mutex);
    _wake.wait(lock, [this] { return _closed || !_entries.empty(); });
    if (_closed) {
        return std::nullopt;
    }
    Entry entry = std::move(_entries.front());
    _entries.pop_front();
    return entry;
}

void FFmpegDecodeQueue::close()
{
    {
        const std::lock_guard<std::mutex> lock(_mutex);
        _closed = true;
        _entries.clear();
    }
    _wake.notify_all();
}

void FFmpegDecodeQueue::_dropToKeyframe(std::size_t first)
{
    for (std::size_t i = _entries.size(); i > first; --i) {
        if (isKeyframe(*_entries[i - 1].packet)) {
            _entries.erase(_entries.begin(), _entries.begin() + static_cast<std::ptrdiff_t>(i - 1));
            _skipped += i - 1;
            _entries.front().afterGap = true;
            return;
        }
    }
    _skipped += _entries.size();
    _entries.clear();
    _awaitingKeyframe = true;
    _behind = true;
}
