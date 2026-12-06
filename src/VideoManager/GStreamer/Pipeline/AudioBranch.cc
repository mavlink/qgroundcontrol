#include "AudioBranch.h"

#include <chrono>
#include <utility>

#include "BranchContext.h"
#include "GStreamerHelpers.h"
#include "GstScoped.h"
#include "GstVideoReceiver.h"

namespace {

// Audio the queue holds at most before it drops the oldest: a hiccup of the sink costs no more delay than this.
constexpr std::chrono::nanoseconds kAudioQueueMaxTime = std::chrono::milliseconds(200);

void setPropertyIfAny(GstElement* element, const char* name, gboolean value)
{
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(element), name)) {
        g_object_set(element, name, value, nullptr);
    }
}

/// Plays as the audio comes, without waiting to preroll, and leaves the pipeline's clock alone: a sink that provides
/// one would become the clock of a pipeline that goes to PLAYING again, and stop it while no audio comes.
void configureAudioOutput(GstElement* sink)
{
    setPropertyIfAny(sink, "sync", FALSE);
    setPropertyIfAny(sink, "async", FALSE);
    setPropertyIfAny(sink, "provide-clock", FALSE);
}

/// autoaudiosink's "element-added", for the platform's sink it picks as it goes to READY.
void configurePickedAudioOutput([[maybe_unused]] GstBin* bin, GstElement* element, [[maybe_unused]] gpointer data)
{
    configureAudioOutput(element);
}

/// decodebin's "pad-added", on a streaming thread: @p data is the audioconvert its decoded audio goes to.
void linkDecodedAudio([[maybe_unused]] GstElement* decodebin, GstPad* pad, gpointer data)
{
    const GStreamer::GstPadPtr convertSink =
        GStreamer::adoptPad(gst_element_get_static_pad(static_cast<GstElement*>(data), "sink"));
    if (!convertSink || gst_pad_is_linked(convertSink.get())) {
        return;
    }
    const GstPadLinkReturn result = gst_pad_link(pad, convertSink.get());
    if (result != GST_PAD_LINK_OK) {
        qCWarning(GstVideoReceiverLog) << "Unable to link the decoded audio:" << gst_pad_link_get_name(result);
    }
}

// The audio's pushes report success whatever became of them: a failure of the player must not end the RTSP stream,
// and its elements post their errors themselves.
GstFlowReturn chainAudioIgnoringFlow(GstPad* pad, GstObject* parent, GstBuffer* buffer)
{
    (void) gst_proxy_pad_chain_default(pad, parent, buffer);
    return GST_FLOW_OK;
}

GstFlowReturn chainAudioListIgnoringFlow(GstPad* pad, GstObject* parent, GstBufferList* list)
{
    (void) gst_proxy_pad_chain_list_default(pad, parent, list);
    return GST_FLOW_OK;
}

/// The player's bin: a "sink" ghost pad on its queue, whose pushes always succeed. Null, logged, when an element is
/// missing.
GStreamer::GstElementPtr buildAudioPlayer(const char* sinkFactory)
{
    GStreamer::GstElementPtr queue = GStreamer::makeElement("queue");
    GStreamer::GstElementPtr decoder = GStreamer::makeElement("decodebin");
    GStreamer::GstElementPtr convert = GStreamer::makeElement("audioconvert");
    GStreamer::GstElementPtr resample = GStreamer::makeElement("audioresample");
    GStreamer::GstElementPtr sink = GStreamer::makeElement(sinkFactory);
    if (!queue || !decoder || !convert || !resample || !sink) {
        qCWarning(GstVideoReceiverLog) << "Unable to play audio: one of queue, decodebin, audioconvert, audioresample"
                                       << "and" << sinkFactory << "is missing";
        return nullptr;
    }

    gst_util_set_object_arg(G_OBJECT(queue.get()), "leaky", "downstream");
    g_object_set(queue.get(), "max-size-buffers", 0u, "max-size-bytes", 0u, "max-size-time",
                 static_cast<guint64>(kAudioQueueMaxTime.count()), nullptr);
    configureAudioOutput(sink.get());
    if (GST_IS_BIN(sink.get())) {
        (void) g_signal_connect(sink.get(), "element-added", G_CALLBACK(configurePickedAudioOutput), nullptr);
    }
    // The ref goes with the handler, so the link never outlives the audioconvert.
    (void) g_signal_connect_data(
        decoder.get(), "pad-added", G_CALLBACK(linkDecodedAudio), gst_object_ref(convert.get()),
        [](gpointer element, GClosure*) { gst_object_unref(element); }, GConnectFlags(0));

    GStreamer::GstElementPtr bin = GStreamer::adoptFloating(gst_bin_new("audio"));
    GstElement* const binQueue = GStreamer::addToBin(bin.get(), std::move(queue), "audio queue");
    GstElement* const binDecoder = GStreamer::addToBin(bin.get(), std::move(decoder), "decodebin");
    GstElement* const binConvert = GStreamer::addToBin(bin.get(), std::move(convert), "audioconvert");
    GstElement* const binResample = GStreamer::addToBin(bin.get(), std::move(resample), "audioresample");
    GstElement* const binSink = GStreamer::addToBin(bin.get(), std::move(sink), "audio sink");
    if (!binQueue || !binDecoder || !binConvert || !binResample || !binSink ||
        !gst_element_link(binQueue, binDecoder) || !gst_element_link_many(binConvert, binResample, binSink, nullptr)) {
        qCWarning(GstVideoReceiverLog) << "Unable to link the audio player";
        return nullptr;
    }

    const GStreamer::GstPadPtr queueSink = GStreamer::adoptPad(gst_element_get_static_pad(binQueue, "sink"));
    GstPad* const ghost = gst_ghost_pad_new("sink", queueSink.get());
    if (!ghost || !gst_element_add_pad(bin.get(), ghost)) {
        qCWarning(GstVideoReceiverLog) << "Unable to add the audio player's sink pad";
        return nullptr;
    }
    gst_pad_set_chain_function(ghost, chainAudioIgnoringFlow);
    gst_pad_set_chain_list_function(ghost, chainAudioListIgnoringFlow);

    GStreamer::markBranch(bin.get(), GStreamer::PipelineBranch::Audio);
    return bin;
}

/// Adds @p element to @p pipeline, links @p pad to its "sink" pad and starts it. False when that fails, with the
/// element taken out of the pipeline again.
bool startAudioElement(GstElement* pipeline, GStreamer::GstElementPtr element, GstPad* pad)
{
    GstElement* const added = GStreamer::addToBin(pipeline, std::move(element), "audio");
    if (!added) {
        return false;
    }
    const GStreamer::GstPadPtr sink = GStreamer::adoptPad(gst_element_get_static_pad(added, "sink"));
    if (sink && (gst_pad_link(pad, sink.get()) == GST_PAD_LINK_OK)) {
        if (gst_element_sync_state_with_parent(added)) {
            return true;
        }
        (void) gst_pad_unlink(pad, sink.get());
    }
    (void) gst_element_set_locked_state(added, TRUE);
    (void) gst_element_set_state(added, GST_STATE_NULL);
    (void) gst_bin_remove(GST_BIN(pipeline), added);
    return false;
}

}  // namespace

AudioBranch::AudioBranch(GstElement* pipeline, const QString& redactedUri, const char* sinkFactory)
    : _pipeline(pipeline)
    , _redactedUri(redactedUri)
    , _sinkFactory(sinkFactory)
{}

bool AudioBranch::link(GstPad* pad)
{
    if (GStreamer::GstElementPtr player = buildAudioPlayer(_sinkFactory)) {
        if (startAudioElement(_pipeline, std::move(player), pad)) {
            qCDebug(GstVideoReceiverLog) << "Playing the audio of" << _redactedUri;
            return true;
        }
        qCWarning(GstVideoReceiverLog) << "Unable to start the audio player of" << _redactedUri;
    }
    _failed = true;

    GStreamer::GstElementPtr discard = GStreamer::makeElement("fakesink");
    if (discard) {
        configureAudioOutput(discard.get());
        GStreamer::markBranch(discard.get(), GStreamer::PipelineBranch::Audio);
    }
    if (!discard || !startAudioElement(_pipeline, std::move(discard), pad)) {
        qCWarning(GstVideoReceiverLog) << "Unable to discard the audio of" << _redactedUri;
    }
    return false;
}

void AudioBranch::onError(const QString& text, const char* debug)
{
    if (_failed) {
        qCDebug(GstVideoReceiverLog) << "Audio error:" << text << "debug:" << (debug ? debug : "(none)");
        return;
    }
    _failed = true;
    qCWarning(GstVideoReceiverLog) << "The audio of" << _redactedUri << "stops, the video goes on:" << text
                                   << "debug:" << (debug ? debug : "(none)");
}
