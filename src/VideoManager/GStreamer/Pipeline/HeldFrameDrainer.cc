#include "HeldFrameDrainer.h"

#include <optional>
#include <utility>

#include <gst/video/gstvideodecoder.h>
#include <gst/video/video-event.h>

#include "GstScoped.h"
#include "H265FrameOrder.h"

namespace {

struct Latency
{
    GstClockTime min = 0;
    GstClockTime max = 0;
};

struct HeldFrameDrainer
{
    /// The decoder's own.
    GstPadChainFunction chain = nullptr;
    bool assumeInOrder = false;
    GStreamer::GstCapsPtr caps{};
    /// What caps tell.
    bool inOrder = false;
    GstClockTime lastPts = GST_CLOCK_TIME_NONE;
    bool reordered = false;
    /// What the decoder reported for the frames it holds, while it holds none.
    std::optional<Latency> reported{};
};

bool tellsFramesInOrder(const GstStructure* h265)
{
    const GValue* const value = gst_structure_get_value(h265, "codec_data");
    GstBuffer* const record = value ? gst_value_get_buffer(value) : nullptr;
    GstMapInfo map;
    if (!record || !gst_buffer_map(record, &map, GST_MAP_READ)) {
        return false;
    }
    const bool inOrder = h265FramesKeepOrder(QByteArrayView(map.data, static_cast<qsizetype>(map.size)));
    gst_buffer_unmap(record, &map);
    return inOrder;
}

void readCaps(HeldFrameDrainer& drainer, GstPad* pad)
{
    GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(gst_pad_get_current_caps(pad));
    if (caps.get() == drainer.caps.get()) {
        return;
    }
    const GstStructure* const structure = (caps && !gst_caps_is_empty(caps.get())) ? gst_caps_get_structure(caps.get(), 0) : nullptr;
    drainer.inOrder = structure && gst_structure_has_name(structure, "video/x-h265") && (drainer.assumeInOrder || tellsFramesInOrder(structure));
    drainer.caps = std::move(caps);
    // The decoder reported another for these.
    drainer.reported.reset();
}

void reportLatency(HeldFrameDrainer& drainer, GstObject* parent, bool holdsFrames)
{
    if (!GST_IS_VIDEO_DECODER(parent)) {
        return;
    }
    auto* const decoder = GST_VIDEO_DECODER(parent);
    if (holdsFrames) {
        if (drainer.reported) {
            gst_video_decoder_set_latency(decoder, drainer.reported->min, drainer.reported->max);
            drainer.reported.reset();
        }
        return;
    }
    Latency latency;
    gst_video_decoder_get_latency(decoder, &latency.min, &latency.max);
    if (latency.min > 0) {
        drainer.reported = latency;
        gst_video_decoder_set_latency(decoder, 0, 0);
    }
}

GstFlowReturn chainAndDrain(GstPad* pad, GstObject* parent, GstBuffer* buffer)
{
    auto* const drainer = static_cast<HeldFrameDrainer*>(pad->chaindata);
    readCaps(*drainer, pad);
    const GstClockTime pts = GST_BUFFER_PTS(buffer);
    if (GST_CLOCK_TIME_IS_VALID(pts)) {
        // A keyframe may start a stream that began again.
        drainer->reordered =
            drainer->reordered || (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT) && GST_CLOCK_TIME_IS_VALID(drainer->lastPts) && (pts < drainer->lastPts));
        drainer->lastPts = pts;
    }
    const bool drains = drainer->inOrder && !drainer->reordered;
    reportLatency(*drainer, parent, !drains);
    const GstFlowReturn result = drainer->chain(pad, parent, buffer);
    if (drains && (result == GST_FLOW_OK)) {
        // GstVideoDecoder drains for a still frame, and goes on decoding with the next one.
        (void) gst_pad_send_event(pad, gst_video_event_new_still_frame(TRUE));
    }
    return result;
}

}  // namespace

namespace GStreamer {

void drainAfterEachH265Frame(GstElement* decoder, bool assumeInOrder)
{
    const GstPadPtr sinkPad = adoptPad(gst_element_get_static_pad(decoder, "sink"));
    if (!sinkPad || !GST_PAD_CHAINFUNC(sinkPad.get())) {
        return;
    }
    auto* const drainer = new HeldFrameDrainer{.chain = GST_PAD_CHAINFUNC(sinkPad.get()), .assumeInOrder = assumeInOrder};
    gst_pad_set_chain_function_full(sinkPad.get(), chainAndDrain, drainer, [](gpointer data) { delete static_cast<HeldFrameDrainer*>(data); });
}

}  // namespace GStreamer
