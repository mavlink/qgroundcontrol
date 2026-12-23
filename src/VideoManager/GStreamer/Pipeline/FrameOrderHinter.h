#pragma once

#include <gst/gst.h>

#include "H264FrameOrderHint.h"

namespace GStreamer {

/// Gives the H.264 byte-stream @p pad pushes, in whole access units, H264FrameOrderHint's hint: for the decoder only, as
/// the buffers that other branches of the pipeline share are left as they are. Any other stream passes.
void hintFrameOrder(GstPad* pad, H264FrameOrderHint::FrameBuffers buffers);

}  // namespace GStreamer
