#pragma once

#include <gst/gst.h>

/// The H.264/H.265 setup GStreamer::SourceFactory::create() gives the depayloaders and parsers it builds or parsebin
/// plugs.
namespace GStreamer::SourceFactory {

/// When @p element is h264parse or h265parse, repeats the codec parameter sets at every IDR, for a camera that sends
/// them only at startup: a recording started mid-stream builds its codec_data from them, and a decoder inserted
/// mid-stream, Android MediaCodec's in particular, starts from them. Keyframe requests go around the parser, which isn't
/// safe with them coming from any thread.
void configureH26xParser(GstElement* element);

/// When @p element is rtph264depay or rtph265depay, gates its output on the parameter sets (gateOnParameterSets()) and,
/// if @p requestKeyframes (the source has a return channel, RTSP's RTCP, that carries a keyframe request upstream),
/// asks for a keyframe after packet loss, and repeats keyframe requests (repeatKeyframeRequests()).
void configureH26xRtpDepayloader(GstElement* element, bool requestKeyframes);

/// Repeats the keyframe requests that pass @p depayloader on their way upstream, its own after packet loss included,
/// while it puts out no keyframe: the link that loses packets loses requests too. Each repeat follows a second after
/// the last one, by the packets' timestamps, so that a slow link isn't given more keyframes while one is on its way;
/// after three the sender doesn't seem to take requests.
void repeatKeyframeRequests(GstElement* depayloader);

/// Whether @p buffer of byte-stream H.264 or H.265 begins an access unit: with a delimiter, a parameter set, an SEI
/// message or the first slice of a picture. False for one that goes on within a frame.
bool startsAccessUnit(GstBuffer* buffer, bool h265);

/// Holds an RTP H.264/H.265 depayloader's byte-stream output back until a full parameter set (SPS and PPS, plus VPS
/// for H.265) has arrived, then emits the parameter sets together with the first slice and removes itself. create()
/// applies it to every depayloader it builds or parsebin plugs; length-prefixed output is left alone.
void gateOnParameterSets(GstPad* depayloaderSrc, bool h265);

}  // namespace GStreamer::SourceFactory
