#include "OrientationTagger.h"

#include <array>
#include <optional>

#include <QtCore/QByteArrayView>

#include "DisplayOrientation.h"
#include "GstScoped.h"

namespace {

std::optional<H26xLayout> layoutOf(GstPad* pad)
{
    const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(gst_pad_get_current_caps(pad));
    const GstStructure* const structure = (caps && !gst_caps_is_empty(caps.get())) ? gst_caps_get_structure(caps.get(), 0) : nullptr;
    const bool h265 = structure && gst_structure_has_name(structure, "video/x-h265");
    if (!h265 && !(structure && gst_structure_has_name(structure, "video/x-h264"))) {
        return std::nullopt;
    }
    const GValue* const codecData = gst_structure_get_value(structure, "codec_data");
    GstBuffer* const configuration = codecData ? gst_value_get_buffer(codecData) : nullptr;
    if (!configuration) {
        return H26xLayout{.h265 = h265};
    }
    // As much of the record as H26xLayout reads.
    std::array<char, 22> head{};
    const gsize size = gst_buffer_extract(configuration, 0, head.data(), head.size());
    return H26xLayout::of(QByteArrayView(head.data(), static_cast<qsizetype>(size)), h265);
}

const char* imageOrientation(const DisplayOrientation& orientation)
{
    static constexpr const char* kTags[2][4] = {
        {"rotate-0", "rotate-90", "rotate-180", "rotate-270"},
        {"flip-rotate-0", "flip-rotate-90", "flip-rotate-180", "flip-rotate-270"},
    };
    return kTags[orientation.mirrored ? 1 : 0][orientation.clockwiseQuarters];
}

GstPadProbeReturn onAccessUnit(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    auto* const tracker = static_cast<DisplayOrientationTracker*>(data);
    GstBuffer* const buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    const std::optional<H26xLayout> layout = buffer ? layoutOf(pad) : std::nullopt;
    GstMapInfo map;
    if (!layout || !gst_buffer_map(buffer, &map, GST_MAP_READ)) {
        return GST_PAD_PROBE_OK;
    }
    const std::optional<DisplayOrientation> previous = tracker->current();
    const std::optional<DisplayOrientation> current = tracker->follow(QByteArrayView(map.data, static_cast<qsizetype>(map.size)), *layout);
    gst_buffer_unmap(buffer, &map);

    const bool keyframe = !GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
    if (current && (keyframe || (current != previous))) {
        (void) gst_pad_push_event(pad, gst_event_new_tag(gst_tag_list_new(GST_TAG_IMAGE_ORIENTATION, imageOrientation(*current), nullptr)));
    }
    return GST_PAD_PROBE_OK;
}

}  // namespace

namespace GStreamer {

void tagDisplayOrientation(GstPad* pad)
{
    (void) gst_pad_add_probe(
        pad, GST_PAD_PROBE_TYPE_BUFFER, onAccessUnit, new DisplayOrientationTracker, [](gpointer data) { delete static_cast<DisplayOrientationTracker*>(data); });
}

}  // namespace GStreamer
