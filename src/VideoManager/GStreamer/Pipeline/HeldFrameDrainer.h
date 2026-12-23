#pragma once

#include <gst/gst.h>

namespace GStreamer {

/// Has @p decoder, a GstVideoDecoder not started yet, give out the frames it holds after each H.265 frame it takes, for
/// one that holds back more than the stream's frame order needs, and report no latency for them. Any other codec's
/// frames pass.
///
/// It does so where the stream tells that no frame is reordered; with @p assumeInOrder in any stream. It stops for good
/// once a frame comes that is shown before the one ahead of it, as the decoder then has to put them in order.
void drainAfterEachH265Frame(GstElement* decoder, bool assumeInOrder);

}  // namespace GStreamer
