#pragma once

#include <gst/gst.h>

namespace GStreamer {

/// Tags the H.264 or H.265 stream @p pad pushes, in whole access units, with the orientation its display orientation
/// SEI messages tell: GStreamer's parsers and decoders pass over them, and qgcqvideosink follows an image-orientation
/// tag. A message holds until the next one, or until a sequence starts without one. The tag is repeated at every
/// keyframe, for a decoder that starts there. A stream without such messages gets no tag.
///
/// For the display only: a muxer would write the tag to the file, whose frames still carry the message, and a player
/// that follows both turns the picture twice.
void tagDisplayOrientation(GstPad* pad);

}  // namespace GStreamer
