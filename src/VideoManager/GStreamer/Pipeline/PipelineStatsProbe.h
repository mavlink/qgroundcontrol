#pragma once

#include <atomic>
#include <chrono>
#include <optional>

#include <gst/gst.h>

#include <QtCore/QMutex>
#include <QtCore/QString>

#include "FrameDelays.h"
#include "KeyframeIntervalMeter.h"
#include "VideoStreamStatsMeter.h"

struct VideoStreamStats;

/// \brief What PipelineSession measures of its stream for VideoStreamStats, apart from its branches.
///
/// The tee's probe notes every buffer that reaches the tee: its size, its delay, and a keyframe's timestamp. sample()
/// adds what the pipeline tells when asked: the RTP packets the source counted itself (GStreamer::rtpPacketCounts(),
/// RTP over UDP) with those its jitter buffer dropped, or else the counters of the source's jitter buffers (RTSP), with
/// the packets their messages told they dropped; the latency and the codec.
class PipelineStatsProbe
{
public:
    /// Streaming thread (the tee's sink pad, so one at a time): @p buffer reached the tee, @p pastTimestamp after its
    /// timestamp if that is known (GStreamer::delayPastTimestamp()).
    void noteBuffer(GstBuffer* buffer, std::optional<std::chrono::nanoseconds> pastTimestamp = std::nullopt);

    /// On the thread that samples: @p message, an element message of the pipeline's bus. Notes the packets a jitter
    /// buffer of the source tells it dropped to stay within its latency
    /// (GStreamer::SourceFactory::reportDroppedPackets()), which sample() counts as lost.
    static void noteElementMessage(GstMessage* message);

    /// Fills the bytes and RTP counters of @p counters, and the RTP, keyframe interval, latency and codec fields of
    /// @p stats, for the stream @p source feeds into @p tee. Either may be null. @p displayedPastTimestampMs: how far
    /// past their timestamps the frames were displayed since the previous sample, if any were. One thread samples.
    void sample(GstElement* source, GstElement* tee, std::optional<double> displayedPastTimestampMs, VideoStreamStatsMeter::Counters& counters, VideoStreamStats& stats);

    /// The latency @p pipeline reports; false when it doesn't answer the latency query.
    static bool queryLatency(GstElement* pipeline, GstClockTime& min, GstClockTime& max);

    /// The codec of the compressed video @p caps describe: "H.264", "H.265", ...; empty without caps.
    static QString codecName(const GstCaps* caps);

private:
    /// Compressed bytes that reached the tee.
    std::atomic<quint64> _bytesReceived = 0;
    /// Of the keyframes at the tee. Only the tee's streaming thread notes them.
    KeyframeIntervalMeter _keyframes;
    /// Of the buffers at the tee, past their timestamps.
    QMutex _teeDelaysMutex;
    FrameDelays _teeDelays;
    /// As of the last sample().
    FrameDelays _teeDelaysAtSample;
    /// The most packets sample() has reported received and lost for a source that counts its own.
    quint64 _rtpPacketsReceived = 0;
    quint64 _rtpPacketsLost = 0;
};
