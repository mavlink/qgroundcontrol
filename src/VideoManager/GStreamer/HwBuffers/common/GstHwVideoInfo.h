#pragma once

#include <gst/gst.h>
#include <gst/video/video-info.h>

namespace GstHw {

/// Parse @p caps into @p info, handling the GStreamer 1.24+ DMA_DRM format that plain gst_video_info_from_caps cannot
/// decode. False on parse failure or null args.
bool dmaDrmAwareVideoInfo(GstCaps* caps, GstVideoInfo* info);

/// False for DMA_DRM caps whose modifier isn't LINEAR: a tiled or driver-chosen layout has no CPU reading, and the
/// GstVideoInfo dmaDrmAwareVideoInfo() derives describes linear rows. True for any other caps.
bool hasCpuLayout(GstCaps* caps);

/// "No modifier" (DRM_FORMAT_MOD_INVALID; <drm_fourcc.h> is Linux-only): the driver resolves a dma-buf's layout.
inline constexpr guint64 kImplicitDrmModifier = (1ULL << 56) - 1;

/// What decides whether a stream's dma-bufs import: its frames share it, and the DMABuf path is disabled by it.
struct DmaBufLayout
{
    guint64 modifier = kImplicitDrmModifier;
    GstVideoFormat format = GST_VIDEO_FORMAT_UNKNOWN;
    int width = 0;
    int height = 0;

    friend bool operator==(const DmaBufLayout&, const DmaBufLayout&) = default;
};

/// The layout of dma-bufs under @p caps, whose dmaDrmAwareVideoInfo() is @p info: with the modifier DMA_DRM caps carry,
/// kImplicitDrmModifier for any others.
DmaBufLayout dmaBufLayout(GstCaps* caps, const GstVideoInfo& info);

/// Rows of @p plane, taken from the first component stored in it: plane and component indices differ in general (AV12's
/// third plane holds component 3, the full-height alpha, not the half-height V component 2). 0 for a plane without
/// components.
int planeHeight(const GstVideoInfo& info, int plane);

}  // namespace GstHw
