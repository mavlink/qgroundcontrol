#include "FrameOrderHinter.h"

#include "GstScoped.h"

namespace {

bool pushesH264ByteStream(GstPad* pad)
{
    const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(gst_pad_get_current_caps(pad));
    const GstStructure* const structure = (caps && !gst_caps_is_empty(caps.get())) ? gst_caps_get_structure(caps.get(), 0) : nullptr;
    return structure && gst_structure_has_name(structure, "video/x-h264") && (g_strcmp0(gst_structure_get_string(structure, "stream-format"), "byte-stream") == 0);
}

GstPadProbeReturn hintAccessUnit(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    GstBuffer* const buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    GstMapInfo map;
    if (!buffer || !pushesH264ByteStream(pad) || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return GST_PAD_PROBE_OK;
    }
    const QByteArray hinted = static_cast<H264FrameOrderHint*>(data)->follow(QByteArrayView(map.data, static_cast<qsizetype>(map.size)));
    gst_buffer_unmap(buffer, &map);
    if (!hinted.isEmpty()) {
        GstBuffer* const replacement = gst_buffer_new_memdup(hinted.constData(), static_cast<gsize>(hinted.size()));
        // A flags type: NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
        (void) gst_buffer_copy_into(replacement, buffer, GST_BUFFER_COPY_METADATA, 0, static_cast<gsize>(-1));
        GST_PAD_PROBE_INFO_DATA(info) = replacement;
        gst_buffer_unref(buffer);
    }
    return GST_PAD_PROBE_OK;
}

}  // namespace

namespace GStreamer {

void hintFrameOrder(GstPad* pad, H264FrameOrderHint::FrameBuffers buffers)
{
    (void) gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, hintAccessUnit, new H264FrameOrderHint(buffers), [](gpointer data) { delete static_cast<H264FrameOrderHint*>(data); });
}

}  // namespace GStreamer
