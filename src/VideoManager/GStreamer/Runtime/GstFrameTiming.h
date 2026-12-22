#pragma once

#include <chrono>
#include <optional>

#include <gst/gst.h>

namespace GStreamer {

/// How far @p element's clock is past the timestamp (PTS) of @p buffer, which @p segment places in the stream; negative
/// ahead of it. nullopt without a clock or a timestamp.
inline std::optional<std::chrono::nanoseconds> delayPastTimestamp(GstElement* element, const GstSegment& segment, GstBuffer* buffer)
{
    if (!GST_BUFFER_PTS_IS_VALID(buffer) || (segment.format != GST_FORMAT_TIME)) {
        return std::nullopt;
    }
    const GstClockTime due = gst_segment_to_running_time(&segment, GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
    const GstClockTime now = gst_element_get_current_running_time(element);
    if (!GST_CLOCK_TIME_IS_VALID(due) || !GST_CLOCK_TIME_IS_VALID(now)) {
        return std::nullopt;
    }
    return std::chrono::nanoseconds(GST_CLOCK_DIFF(due, now));
}

}  // namespace GStreamer
