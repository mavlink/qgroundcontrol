#include "PipelineStatsProbe.h"

#include <algorithm>
#include <utility>

#include <QtCore/QMutexLocker>
#include <QtCore/QString>

#include "GStreamerHelpers.h"
#include "GstRtpPacketProbe.h"
#include "GstScoped.h"
#include "VideoStreamStats.h"

namespace {

// On a jitter buffer: the packets its "drop-msg" messages told it dropped to stay within its latency. Kept with the
// element, as its "stats" are, so that both go when rtspsrc replaces its jitter buffers on a reconnect.
constexpr char kDroppedOnLatencyKey[] = "qgc-dropped-on-latency";

struct JitterBufferTotals
{
    bool found = false;
    quint64 packetsPushed = 0;
    /// Never arrived, by the jitter buffer's count ("num-lost"): those that came too late as well, and the sequence
    /// numbers a sender skipped when it started over.
    quint64 packetsLost = 0;
    /// Dropped on arrival to stay within the latency.
    quint64 packetsDroppedOnLatency = 0;
    quint64 packetsLate = 0;
    quint64 packetsDuplicate = 0;
    quint64 rtxRequested = 0;
    quint64 rtxRecovered = 0;
    guint64 maxJitterNs = 0;
};

/// The "stats" of every rtpjitterbuffer in @p bin added up, rtspsrc's internal ones included.
JitterBufferTotals jitterBufferTotals(GstElement* bin)
{
    JitterBufferTotals totals;
    if (!bin || !GST_IS_BIN(bin)) {
        return totals;
    }
    const auto addStats = [](const GValue* item, gpointer data) {
        auto* const element = GST_ELEMENT(g_value_get_object(item));
        if (g_strcmp0(GStreamer::factoryNameOf(GST_OBJECT_CAST(element)), "rtpjitterbuffer") != 0) {
            return;
        }
        GstStructure* rawStats = nullptr;
        g_object_get(element, "stats", &rawStats, nullptr);
        const GStreamer::GstStructurePtr stats = GStreamer::adoptStructure(rawStats);
        const auto field = [&stats](const char* name) {
            guint64 value = 0;
            return (stats && gst_structure_get_uint64(stats.get(), name, &value)) ? value : guint64(0);
        };
        auto* const sum = static_cast<JitterBufferTotals*>(data);
        sum->found = true;
        sum->packetsPushed += field("num-pushed");
        sum->packetsLost += field("num-lost");
        sum->packetsDroppedOnLatency += GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(element), kDroppedOnLatencyKey));
        sum->packetsLate += field("num-late");
        sum->packetsDuplicate += field("num-duplicates");
        sum->rtxRequested += field("rtx-count");
        sum->rtxRecovered += field("rtx-success-count");
        sum->maxJitterNs = std::max(sum->maxJitterNs, field("avg-jitter"));
    };
    GstIterator* const elements = gst_bin_iterate_recurse(GST_BIN(bin));
    // rtspsrc adds its rtpbin, and rtpbin its jitter buffers, while the stream runs.
    while (gst_iterator_foreach(elements, addStats, &totals) == GST_ITERATOR_RESYNC) {
        gst_iterator_resync(elements);
        totals = {};
    }
    gst_iterator_free(elements);
    return totals;
}

}  // namespace

QString PipelineStatsProbe::codecName(const GstCaps* caps)
{
    if (!caps || gst_caps_is_empty(caps) || gst_caps_is_any(caps)) {
        return {};
    }
    const GstStructure* const structure = gst_caps_get_structure(caps, 0);
    static constexpr std::pair<const char*, const char*> kCodecs[] = {
        {"video/x-h264", "H.264"}, {"video/x-h265", "H.265"}, {"video/x-av1", "AV1"}, {"video/x-vp8", "VP8"}, {"video/x-vp9", "VP9"}, {"image/jpeg", "MJPEG"},
    };
    for (const auto& [mediaType, codec] : kCodecs) {
        if (gst_structure_has_name(structure, mediaType)) {
            return QString::fromLatin1(codec);
        }
    }
    gint mpegVersion = 0;
    if (gst_structure_has_name(structure, "video/mpeg") && gst_structure_get_int(structure, "mpegversion", &mpegVersion)) {
        return QStringLiteral("MPEG-%1").arg(mpegVersion);
    }
    return QString::fromUtf8(gst_structure_get_name(structure));
}

void PipelineStatsProbe::noteBuffer(GstBuffer* buffer, std::optional<std::chrono::nanoseconds> pastTimestamp)
{
    (void) _bytesReceived.fetch_add(gst_buffer_get_size(buffer), std::memory_order_relaxed);
    if (pastTimestamp) {
        const QMutexLocker locker(&_teeDelaysMutex);
        _teeDelays.note(*pastTimestamp);
    }
    if (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)) {
        return;
    }
    const GstClockTime time = GST_BUFFER_PTS_IS_VALID(buffer) ? GST_BUFFER_PTS(buffer) : GST_BUFFER_DTS(buffer);
    if (GST_CLOCK_TIME_IS_VALID(time)) {
        _keyframes.note(std::chrono::nanoseconds(time));
    }
}

void PipelineStatsProbe::noteElementMessage(GstMessage* message)
{
    const GstStructure* const structure = gst_message_get_structure(message);
    GstObject* const jitterBuffer = GST_MESSAGE_SRC(message);
    guint dropped = 0;
    // "num-too-late", the message's other count, is "num-late" of the jitter buffer's stats.
    if (!structure || !jitterBuffer || !gst_structure_has_name(structure, "drop-msg") || !gst_structure_get_uint(structure, "num-drop-on-latency", &dropped) || (dropped == 0)) {
        return;
    }
    const gsize total = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(jitterBuffer), kDroppedOnLatencyKey)) + dropped;
    g_object_set_data(G_OBJECT(jitterBuffer), kDroppedOnLatencyKey, GSIZE_TO_POINTER(total));
}

void PipelineStatsProbe::sample(GstElement* source, GstElement* tee, std::optional<double> displayedPastTimestampMs, VideoStreamStatsMeter::Counters& counters,
                                VideoStreamStats& stats)
{
    counters.bytesReceived = _bytesReceived.load(std::memory_order_relaxed);

    counters.rtp.reset();
    stats.jitterMs = -1.0;
    stats.packetsLate = -1;
    stats.packetsDuplicate = -1;
    stats.rtxRequested = -1;
    stats.rtxRecovered = -1;
    const JitterBufferTotals jitterBuffers = jitterBufferTotals(source);
    if (jitterBuffers.found) {
        stats.jitterMs = static_cast<double>(jitterBuffers.maxJitterNs) / GST_MSECOND;
        stats.packetsLate = static_cast<qint64>(jitterBuffers.packetsLate);
        stats.packetsDuplicate = static_cast<qint64>(jitterBuffers.packetsDuplicate);
        stats.rtxRequested = static_cast<qint64>(jitterBuffers.rtxRequested);
        stats.rtxRecovered = static_cast<qint64>(jitterBuffers.rtxRecovered);
    }
    if (const std::optional<GStreamer::RtpPacketCounts> packets = GStreamer::rtpPacketCounts(source)) {
        // Those a jitter buffer had no use for are lost as well: too late for it, or dropped to stay within its latency.
        // Received are the others that arrived, not those it pushed: it holds packets back for its latency, so a sample
        // could count the losses among them alone. A packet that arrives late is no longer lost, but the meter takes a
        // counter that shrank for one that started again from zero: the counts it is given only grow, and the next
        // packets make up for the difference.
        const quint64 packetsDropped = jitterBuffers.packetsLate + jitterBuffers.packetsDroppedOnLatency;
        _rtpPacketsLost = std::max(_rtpPacketsLost, packets->packetsLost + packetsDropped);
        _rtpPacketsReceived = std::max(_rtpPacketsReceived, packets->packetsReceived - std::min(packets->packetsReceived, packetsDropped));
        counters.rtp = VideoStreamStatsMeter::RtpCounters{.packetsReceived = _rtpPacketsReceived, .packetsLost = _rtpPacketsLost};
        if (!jitterBuffers.found) {
            stats.jitterMs = packets->jitterMs;
        }
    } else if (jitterBuffers.found) {
        counters.rtp =
            VideoStreamStatsMeter::RtpCounters{.packetsReceived = jitterBuffers.packetsPushed, .packetsLost = jitterBuffers.packetsLost + jitterBuffers.packetsDroppedOnLatency};
    }

    stats.keyframeIntervalMs = _keyframes.intervalMs();

    FrameDelays teeDelays;
    {
        const QMutexLocker locker(&_teeDelaysMutex);
        teeDelays = _teeDelays - std::exchange(_teeDelaysAtSample, _teeDelays);
    }
    stats.latencyMs = -1.0;
    if (const std::optional<double> teePastTimestampMs = teeDelays.averageMs(); teePastTimestampMs && displayedPastTimestampMs) {
        // An RTP packet's timestamp is its arrival, ahead of the jitter buffer. Other timestamps are the sender's, ahead
        // of the arrival or behind it: those frames count from the tee, as does one that is early for its timestamp.
        const double arrivedPastTimestampMs = counters.rtp ? std::min(*teePastTimestampMs, 0.0) : *teePastTimestampMs;
        stats.latencyMs = std::max(*displayedPastTimestampMs - arrivedPastTimestampMs, 0.0);
    }

    const GStreamer::GstPadPtr teeSink = GStreamer::adoptPad(tee ? gst_element_get_static_pad(tee, "sink") : nullptr);
    const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(teeSink ? gst_pad_get_current_caps(teeSink.get()) : nullptr);
    stats.codec = codecName(caps.get());
}

bool PipelineStatsProbe::queryLatency(GstElement* pipeline, GstClockTime& min, GstClockTime& max)
{
    if (!pipeline) {
        return false;
    }
    const GStreamer::GstQueryPtr query = GStreamer::adoptQuery(gst_query_new_latency());
    if (!gst_element_query(pipeline, query.get())) {
        return false;
    }
    gboolean live = FALSE;
    gst_query_parse_latency(query.get(), &live, &min, &max);
    return true;
}
