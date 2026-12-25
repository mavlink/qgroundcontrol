#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QtTypes>

/// The delays of a stream's frames, added up as they pass one place, for VideoStreamStats::latencyMs. Not thread-safe.
struct FrameDelays
{
    quint64 frames = 0;
    std::chrono::nanoseconds total{0};

    void note(std::chrono::nanoseconds delay)
    {
        ++frames;
        total += delay;
    }

    /// Those noted since @p since, an earlier value; all of them when @p since counts more, as they started over.
    FrameDelays operator-(const FrameDelays& since) const { return (frames >= since.frames) ? FrameDelays{.frames = frames - since.frames, .total = total - since.total} : *this; }

    /// nullopt without a frame.
    std::optional<double> averageMs() const
    {
        if (frames == 0) {
            return std::nullopt;
        }
        return std::chrono::duration<double, std::milli>(total).count() / static_cast<double>(frames);
    }
};
