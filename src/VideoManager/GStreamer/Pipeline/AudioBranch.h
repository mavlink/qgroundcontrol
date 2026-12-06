#pragma once

#include <gst/gst.h>

#include <QtCore/QString>

/// \brief Plays an RTSP stream's audio: the source bin's audio pad ! queue ! decodebin ! audioconvert ! audioresample
/// ! audio sink, in a bin of its own marked GStreamer::PipelineBranch::Audio.
///
/// Built once the source bin exposes its audio pad (GStreamer::SourceFactory::kAudioPadName). decodebin plugs the
/// depayloader, parser and decoder of whatever codec the stream has: AAC (MPEG4-GENERIC), Opus, G.711 and others. The
/// sink plays each buffer as it comes (sync=false), so the audio is as fresh as the network brings it and isn't held to
/// the picture: it can be ahead of or behind the video by the difference of their latencies. The leaky queue drops
/// the oldest audio when the sink falls behind, and the sink provides no clock, so the pipeline keeps its own.
///
/// The audio never fails the stream: what the bin's elements return to a push goes no further than its sink pad, so
/// audio that can't be decoded or played goes silent while the video goes on. Its errors reach the bus, for the
/// session to hand to onError().
///
/// Threading: the receiver's worker, except decodebin's pad-added (a streaming thread). The pipeline owns the bin.
class AudioBranch
{
public:
    /// @p sinkFactory: the audio sink's element factory.
    AudioBranch(GstElement* pipeline, const QString& redactedUri, const char* sinkFactory = "autoaudiosink");

    AudioBranch(const AudioBranch&) = delete;
    AudioBranch& operator=(const AudioBranch&) = delete;

    /// Plays @p pad, the source bin's audio pad, which must not be linked yet. False, logged, when the player can't be
    /// built or started: the pad then goes to a fakesink, as a pad left unlinked would fail its RTSP stream.
    bool link(GstPad* pad);

    /// Logs @p text and @p debug, an error from the branch: the first one as a warning, the others, which follow from
    /// it, for debugging.
    void onError(const QString& text, const char* debug);

private:
    GstElement* _pipeline;
    const QString _redactedUri;
    const char* const _sinkFactory;
    bool _failed = false;
};
