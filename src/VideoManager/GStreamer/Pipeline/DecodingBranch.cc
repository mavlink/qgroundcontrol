#include "DecodingBranch.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <gst/gst.h>

#include <QtCore/QCoreApplication>

#include "FrameOrderHinter.h"
#include "GStreamerDecoderRanks.h"
#include "GStreamerHelpers.h"
#include "GStreamerLibavWorkaround.h"
#include "GstVideoReceiver.h"
#include "HeldFrameDrainer.h"
#include "HwBuffers/HwBuffers.h"
#include "OrientationTagger.h"
#include "PipelineDotDumper.h"
#include "PipelineStatsProbe.h"
#include "StreamSupervisor.h"
#include "StreamWatchdog.h"
#include "VideoDecoderOptions.h"
#include "gstqgc/GstQgcSinkBin.h"
#include "gstqgc/gstqgcqvideosink.h"

namespace {

constexpr guint kDisplayQueueMaxBuffers = 2;

/// For the hardware decoders of the platform.
#if defined(Q_OS_ANDROID) || defined(Q_OS_APPLE)
constexpr auto kHintedFrameBuffers = H264FrameOrderHint::FrameBuffers::Fewest;
#else
constexpr auto kHintedFrameBuffers = H264FrameOrderHint::FrameBuffers::OneSpare;
#endif

/// decodebin3's "select-stream": only video is decoded, so that no audio decoder is built. decodebin3 asks on the
/// streaming thread that brings the stream. A SELECT_STREAMS event can't be sent from there: sending it takes the
/// decoder's state lock, which a state change holds while it waits for that thread to stop.
gint decodeVideoOnly([[maybe_unused]] GstElement* decodebin, [[maybe_unused]] GstStreamCollection* collection, GstStream* stream, [[maybe_unused]] gpointer data)
{
    return ((gst_stream_get_stream_type(stream) & GST_STREAM_TYPE_VIDEO) != 0) ? 1 : 0;
}

/// Whether a live source feeds @p decodebin, as the decoders inside it ask their own upstream.
bool fedByLiveSource(GstElement* decodebin)
{
    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(decodebin, "sink"));
    const GStreamer::GstQueryPtr query = GStreamer::adoptQuery(gst_query_new_latency());
    gboolean live = FALSE;
    if (sinkPad && gst_pad_peer_query(sinkPad.get(), query.get())) {
        gst_query_parse_latency(query.get(), &live, nullptr, nullptr);
    }
    return live;
}

/// Has @p decoder give out each frame as soon as it can, as it does by itself behind a live source. Each property is
/// set where the decoder has it and takes the value.
void decodeWithoutDelay(GstElement* decoder)
{
    GObject* const object = G_OBJECT(decoder);
    // libav: every frame thread holds a frame back.
    gst_util_set_object_arg(object, "thread-type", "slice");
    // nvcodec: frames held back to pipeline decoding with display.
    gst_util_set_object_arg(object, "max-display-delay", "0");
    // The stateless H.264 decoders (va, d3d11, d3d12, v4l2sl, nv; GStreamer 1.20): a frame leaves the picture buffer
    // once its place in the output order is known, not when the buffer is full.
    gst_util_set_object_arg(object, "compliance", "normal");
}

/// Has @p decoder, where it is a libav one, decode @p threads frames at once, each on a thread of its own. By itself
/// it decodes a live stream on slice threads only, which leave a stream whose frames have one slice on one core. On
/// frame threads it holds back a frame less than it has threads, and reports a frame of latency for each thread: a
/// sink that syncs to the clock shows the picture that much later. Returns the threads it set, 0 for none.
int decodeOnFrameThreads(GstElement* decoder, int threads)
{
    GObjectClass* const decoderClass = G_OBJECT_GET_CLASS(decoder);
    if ((threads <= 1) || !g_object_class_find_property(decoderClass, "thread-type") || !g_object_class_find_property(decoderClass, "max-threads")) {
        return 0;
    }
    threads = std::min(threads, kMaxDecoderFrameThreads);
    gst_util_set_object_arg(G_OBJECT(decoder), "thread-type", "frame");
    g_object_set(decoder, "max-threads", threads, nullptr);
    return threads;
}

/// Whether the stream @p caps describe is compressed video that none of the decoders decodebin3 plugs, those ranked
/// for autoplugging, takes. False for anything else, raw video included, which decodebin3 passes on as it is.
bool lacksDecoder(const GstCaps* caps)
{
    if (!caps || gst_caps_is_any(caps) || gst_caps_is_empty(caps)) {
        return false;
    }
    const gchar* const mediaType = gst_structure_get_name(gst_caps_get_structure(caps, 0));
    if (!(g_str_has_prefix(mediaType, "video/") || g_str_has_prefix(mediaType, "image/")) || (g_strcmp0(mediaType, "video/x-raw") == 0)) {
        return false;
    }
    GList* const decoders = gst_element_factory_list_get_elements(GST_ELEMENT_FACTORY_TYPE_DECODER, GST_RANK_MARGINAL);
    GList* const candidates = gst_element_factory_list_filter(decoders, caps, GST_PAD_SINK, FALSE);
    gst_plugin_feature_list_free(decoders);
    const bool lacking = (candidates == nullptr);
    gst_plugin_feature_list_free(candidates);
    return lacking;
}

bool isInside(GstObject* object, GstElement* element)
{
    return element && object && gst_object_has_as_ancestor(object, GST_OBJECT_CAST(element));
}

}  // namespace

DecodingBranch::DecodingBranch(const BranchContext& context, Listener& listener, bool lowLatency, int softwareDecoderThreads)
    : _context(context)
    , _listener(listener)
    , _lowLatency(lowLatency)
    , _softwareDecoderThreads(softwareDecoderThreads)
    , _retryBackoff(StreamSupervisor::kDefaultBackoff)
    , _retryTask(context.scheduler, context.session)
{}

DecodingBranch::~DecodingBranch()
{
    reset();
}

bool DecodingBranch::build()
{
    if (!_head.build(_context.pipeline, _context.tee, GStreamer::PipelineBranch::Decoding, "display")) {
        return false;
    }
    GstElement* const queue = _head.queue();

    // Tiny and leaky: the live display must drop its oldest frame on backpressure, never stall the tee. The
    // backpressure comes late, though: ahead of its decoder, decodebin3's multiqueue first buffers the stream, by
    // time and with no limit on buffers. It holds its min-interleave-time: 250 ms by default, the decoder's latency
    // plus 100 ms once the decoder reports one, and no less than the pipeline's latency. Only a
    // decoder that falls further behind than that makes this queue leak.
    gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");
    g_object_set(queue, "max-size-buffers", kDisplayQueueMaxBuffers, "max-size-bytes", 0, "max-size-time", G_GUINT64_CONSTANT(0), nullptr);

    // "overrun" announces a leak; the gate's probe sees whether one followed.
    _head.onOverrun(G_CALLBACK(_onQueueOverrun), this);
    const GStreamer::GstPadPtr queueSrc = GStreamer::adoptPad(gst_element_get_static_pad(queue, "src"));
    // Ahead of the gate and the valve: a message that arrives while they are closed holds for the frames after it.
    GStreamer::tagDisplayOrientation(queueSrc.get());
    if (_lowLatency) {
        GStreamer::hintFrameOrder(queueSrc.get(), kHintedFrameBuffers);
    }
    (void) _keyframeGate.add(queueSrc.get(), GST_PAD_PROBE_TYPE_BUFFER, _gateProbe, this);
    return true;
}

void DecodingBranch::reset()
{
    _retryTask.cancel();
    _keyframeGate.remove();
    _removeDecoder();
    _sinkFrameProbe.remove();
    _sink.reset();
    _qvideosink.reset();
    _sinkStatsAtStart = {};
    _setDecoding(false);
    _head.reset();
}

void DecodingBranch::setVideoSink(const GstQgc::SinkBin* sink)
{
    GstElement* const bin = sink ? sink->bin.get() : nullptr;
    if (bin == _sink.get()) {
        return;
    }

    // A new sink gets a decoder at once, and the tries that follow one that fails start over.
    _retryTask.cancel();
    _retryBackoff.reset();
    _removeDecoder();
    _sinkFrameProbe.remove();
    _retireSinkCounts();
    _sink.reset();
    _qvideosink.reset();
    _sinkStatsAtStart = {};
    _setDecoding(false);

    if (!bin || !sink->qvideosink) {
        return;
    }

    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(bin, "sink"));
    if (!sinkPad) {
        qCCritical(GstVideoReceiverLog) << "The video sink has no sink pad" << _context.redactedUri;
        return;
    }
    _sink = GStreamer::adoptElement(GST_ELEMENT(gst_object_ref(bin)));
    _qvideosink = GStreamer::adoptElement(GST_ELEMENT(gst_object_ref(sink->qvideosink.get())));
    _sinkStatsAtStart = GstQgc::sinkStats(_qvideosink.get());
    _sinkStatsAtSample = _sinkStatsAtStart;
    _gpuCountersAtStart = GstHwPathTelemetry::snapshot();
    GStreamer::markBranch(_sink.get(), GStreamer::PipelineBranch::Decoding);
    (void) _sinkFrameProbe.add(sinkPad.get(), GST_PAD_PROBE_TYPE_BUFFER, _sinkProbe, this);

    if (_streaming) {
        _insertDecoder();
    }
}

void DecodingBranch::onSourceStreaming()
{
    _streaming = true;
    if (_sink && !_decoder) {
        _insertDecoder();
    }
}

void DecodingBranch::restartDecoder(const char* reason, const QString& cause)
{
    if (!_decoder) {
        return;
    }

    // Once given up, each try is one decoder.
    const bool givenUp = _failing || (++_restartsWithoutFrame > kMaxDecoderRestarts);
    // A decoder that brought no frame, though it replaced one that failed or was given a keyframe to decode: with
    // the same ranks decodebin3 would plug it again. One that only waits for a keyframe isn't at fault.
    if (!_decoding && (_failing || (_restartsWithoutFrame > 1) || _keyframeFed.load(std::memory_order_relaxed))) {
        _demoteFailedDecoder();
    }
    _removeDecoder();
    _setDecoding(false);
    if (givenUp) {
        qCDebug(GstVideoReceiverLog) << "Decoder failing, last:" << reason << _context.redactedUri;
        _giveUp(cause);
        return;
    }

    qCDebug(GstVideoReceiverLog) << "Restarting the decoder after" << reason << _context.redactedUri;
    ++_decoderRestarts;
    _insertDecoder();
}

void DecodingBranch::failDecoder(const QString& cause)
{
    if (!_decoder) {
        return;
    }
    _removeDecoder();
    _setDecoding(false);
    _giveUp(cause);
}

bool DecodingBranch::isCurrent(GstObject* source) const
{
    return _head.contains(source) || isInside(source, _decoder.get()) || (_decoder && isInside(source, _sink.get()));
}

GstQgc::PathStats DecodingBranch::sinkPathStats() const
{
    if (!_qvideosink) {
        return {};
    }
    GstQgc::PathStats out = GstQgc::formatSinkStats(GstQgc::sinkStats(_qvideosink.get()) - _sinkStatsAtStart);
    out.line += HwBuffers::extraPathStatsSince(_gpuCountersAtStart);
    return out;
}

DecodingBranch::StatsSample DecodingBranch::sampleStats()
{
    const GstQgc::SinkStats stats = GstQgc::sinkStats(_qvideosink.get());
    const GstQgc::SinkStats sinceStart = stats - _sinkStatsAtStart;
    const GstQgc::SinkStats sinceSample = stats - std::exchange(_sinkStatsAtSample, stats);

    quint64 busiestPathFrames = 0;
    for (std::size_t i = 0; i < GstHw::kPathCount; ++i) {
        if (sinceSample.pathFrames[i] > busiestPathFrames) {
            busiestPathFrames = sinceSample.pathFrames[i];
            _displayPath = QString::fromLatin1(GstHw::toString(HwVideoBufferPath(i)));
        }
    }
    return {
        .framesDisplayed = _retiredFramesDisplayed + sinceStart.displayed(),
        .framesDropped = _framesDropped.load(std::memory_order_relaxed) + _retiredFramesSuperseded + sinceStart.superseded,
        .displayPath = _displayPath,
        .gpuFallbacks = _retiredGpuFallbacks + sinceStart.gpuFallbacks,
        .decoderRestarts = _decoderRestarts,
        .pastTimestampMs = sinceSample.pastTimestamp.averageMs(),
    };
}

void DecodingBranch::_retireSinkCounts()
{
    if (!_qvideosink) {
        return;
    }
    const GstQgc::SinkStats counts = GstQgc::sinkStats(_qvideosink.get()) - _sinkStatsAtStart;
    _retiredFramesDisplayed += counts.displayed();
    _retiredFramesSuperseded += counts.superseded;
    _retiredGpuFallbacks += counts.gpuFallbacks;
}

void DecodingBranch::_insertDecoder()
{
    _retryTask.cancel();
    // decodebin3 gets no stream that no decoder takes. Not every decodebin3 reports the missing plugin for one
    // (failDecoder()): GStreamer 1.24's refuses the stream's caps instead, which fails the push into it as not
    // negotiated.
    const GStreamer::GstPadPtr teeSink = GStreamer::adoptPad(gst_element_get_static_pad(_context.tee, "sink"));
    const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(teeSink ? gst_pad_get_current_caps(teeSink.get()) : nullptr);
    if (lacksDecoder(caps.get())) {
        _giveUp(QCoreApplication::translate("DecodingBranch", "No decoder for %1 video is available.").arg(PipelineStatsProbe::codecName(caps.get())));
        return;
    }
    if (_tryInsertDecoder()) {
        return;
    }
    // Without a decoder no frame is due at the sink, so neither the watchdog nor a bus error would ever report this.
    _giveUp(QCoreApplication::translate("DecodingBranch", "The video decoder could not be set up."));
}

void DecodingBranch::_giveUp(const QString& cause)
{
    const std::chrono::milliseconds delay = _retryBackoff.next();
    qCDebug(GstVideoReceiverLog) << "No decoder for now, the next try follows in" << delay.count() << "ms" << _context.redactedUri;
    (void) _retryTask.schedule(delay, [this]() {
        if (_sink && _streaming && !_decoder) {
            qCDebug(GstVideoReceiverLog) << "Trying a decoder again" << _context.redactedUri;
            _insertDecoder();
        }
    });
    if (!std::exchange(_failing, true)) {
        _listener.onDecoderFailed(cause);
    }
}

bool DecodingBranch::_tryInsertDecoder()
{
    // Before the sink and the decoder join: the pipeline hands them the contexts of the device Qt renders with.
    HwBuffers::provideGraphicsContexts(_context.pipeline);
    if (!gst_bin_add(GST_BIN(_context.pipeline), _sink.get())) {
        qCWarning(GstVideoReceiverLog) << "Failed to add the video sink" << _context.redactedUri;
        return false;
    }
    // PAUSED (not READY) negotiates downstream caps before the decoder pushes; PLAYING once linked.
    (void) gst_element_set_state(_sink.get(), GST_STATE_PAUSED);

    _decoder = GStreamer::makeElement("decodebin3");
    if (!_decoder) {
        qCWarning(GstVideoReceiverLog) << "gst_element_factory_make('decodebin3') failed";
        GStreamer::disposeChild(_sink.get());
        return false;
    }
    GStreamer::markBranch(_decoder.get(), GStreamer::PipelineBranch::Decoding);
    TeeBranchHead::absorbFlowErrors(_decoder.get());
    (void) _decoderElementAdded.connect(_decoder.get(), "deep-element-added", G_CALLBACK(_onDecoderElementAdded), this);
    (void) _decoderPadAdded.connect(_decoder.get(), "pad-added", G_CALLBACK(_onDecoderPadAdded), this);
    (void) g_signal_connect(_decoder.get(), "select-stream", G_CALLBACK(decodeVideoOnly), nullptr);

    if (!gst_bin_add(GST_BIN(_context.pipeline), _decoder.get()) || !gst_element_sync_state_with_parent(_decoder.get()) || !gst_element_link(_head.valve(), _decoder.get())) {
        qCWarning(GstVideoReceiverLog) << "Unable to insert the decoder" << _context.redactedUri;
        _removeDecoder();
        return false;
    }
    // The clock paces frames stamped as they arrived. Behind a source that isn't live (tcp://) they are stamped from
    // zero, while the pipeline's time has run since it started: each would be late for the clock, which paces none.
    g_object_set(_qvideosink.get(), "sync", static_cast<gboolean>(!_lowLatency && fedByLiveSource(_decoder.get())), nullptr);
    _context.dotDumper->dump(_context.pipeline, "pipeline-with-decoder");

    (void) _insertions.fetch_add(1, std::memory_order_relaxed);
    _context.watchdog->startSinkClock(_context.watchdog->now());
    _gateClosed.store(false, std::memory_order_relaxed);
    // Without a keyframe the new decoder has nothing to start from until the stream's next one.
    _head.open();
    // After the valve opened: a keyframe that passed the gate before went nowhere.
    _keyframeFed.store(false, std::memory_order_relaxed);

    qCDebug(GstVideoReceiverLog) << "Decoder inserted" << _context.redactedUri;
    return true;
}

void DecodingBranch::_removeDecoder()
{
    _head.close();
    // The sink first: going NULL releases a decoder thread waiting inside it, so the decoder can stop.
    if (_sink) {
        GStreamer::disposeChild(_sink.get());
    }
    if (_decoder) {
        _decoderPadAdded.disconnect();
        _decoderElementAdded.disconnect();
        // Flushed: vtdec, when it failed to open its session, may leave its output thread waiting for frames, for which
        // going NULL would wait forever.
        GStreamer::flushAndDisposeChild(_decoder.get());
        _decoder.reset();
        _pluggedDecoder.reset();
        _hardwareDecoder = false;
        _setDecoderName(QString());
        _context.dotDumper->dump(_context.pipeline, "pipeline-decoding-stopped");
    }
}

void DecodingBranch::_linkDecoderPad(GstPad* pad)
{
    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(_sink.get(), "sink"));
    const GstPadLinkReturn linkResult = sinkPad ? gst_pad_link(pad, sinkPad.get()) : GST_PAD_LINK_WRONG_HIERARCHY;
    if (linkResult != GST_PAD_LINK_OK) {
        qCWarning(GstVideoReceiverLog) << "Unable to link the decoder to the video sink:" << gst_pad_link_get_name(linkResult);
        restartDecoder("link failure", QCoreApplication::translate("DecodingBranch", "The video decoder could not be linked to the display."));
        return;
    }
    (void) gst_element_sync_state_with_parent(_sink.get());
    // The sink posted LATENCY when it was added, with nothing linked to it yet, so that recalculation failed. Without
    // this one it would take its first frames for late ones, until another element posted LATENCY.
    (void) gst_bin_recalculate_latency(GST_BIN(_context.pipeline));
    _context.dotDumper->dump(_context.pipeline, "pipeline-with-videosink");
}

void DecodingBranch::_demoteFailedDecoder()
{
    if (!_hardwareDecoder || !_pluggedDecoder) {
        return;
    }
    // Every decoder fails on a device that was removed, and none is at fault.
    if (HwBuffers::graphicsDeviceLost()) {
        return;
    }
    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(_pluggedDecoder.get(), "sink"));
    GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(sinkPad ? gst_pad_get_current_caps(sinkPad.get()) : nullptr);
    if (!caps && sinkPad) {
        // A decoder that failed as it was given the stream's caps has not taken them; the pad that sent them has.
        const GStreamer::GstPadPtr peer = GStreamer::adoptPad(gst_pad_get_peer(sinkPad.get()));
        caps = GStreamer::adoptCaps(peer ? gst_pad_get_current_caps(peer.get()) : nullptr);
    }
    if (caps && GStreamer::demoteFailedDecoder(_decoderName.toUtf8().constData(), caps.get())) {
        qCWarning(GstVideoReceiverLog) << "The hardware decoder" << _decoderName << "brought no frame: the next decoder takes over" << _context.redactedUri;
    }
}

void DecodingBranch::_onFirstFrame(quint64 insertion)
{
    if (!_decoder || (insertion != _insertions.load(std::memory_order_relaxed))) {
        return;
    }
    _restartsWithoutFrame = 0;
    _failing = false;
    _retryBackoff.reset();
    _setDecoding(true);
}

void DecodingBranch::_setDecoding(bool decoding)
{
    if (decoding == _decoding) {
        return;
    }
    _decoding = decoding;
    qCDebug(GstVideoReceiverLog) << (decoding ? "Decoding started" : "Decoding stopped") << _context.redactedUri;
    _listener.onDecodingChanged(decoding);
}

void DecodingBranch::_setDecoderName(const QString& name)
{
    if (name == _decoderName) {
        return;
    }
    _decoderName = name;
    _listener.onDecoderNameChanged(name);
}

void DecodingBranch::_onQueueOverrun(GstElement* /*queue*/, gpointer data)
{
    auto* const self = static_cast<DecodingBranch*>(data);
    // No frame is lost yet: the queue looks again once this returns, and leaks its oldest buffer only if it is still
    // full. The decoder may have taken one meanwhile.
    (void) self->_overruns.fetch_add(1, std::memory_order_relaxed);
}

GstPadProbeReturn DecodingBranch::_gateProbe(GstPad* /*pad*/, GstPadProbeInfo* info, gpointer data)
{
    auto* const self = static_cast<DecodingBranch*>(data);
    const GstBuffer* const buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    // The gate never drops a keyframe.
    if (buffer && !GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)) {
        self->_keyframeFed.store(true, std::memory_order_relaxed);
    }
    // The queue marks the buffer that follows a leak. Each overrun before it leaked one buffer, as the queue fills by
    // buffer count only. An overrun before a buffer without the mark leaked nothing, and is forgotten: it would be
    // taken for the leak behind a mark that upstream sets later, for a loss ahead of the tee.
    if (buffer && GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DISCONT)) {
        const quint64 leaked = self->_overruns.exchange(0, std::memory_order_relaxed);
        (void) self->_framesDropped.fetch_add(leaked, std::memory_order_relaxed);
        if ((leaked > 0) && !self->_gateClosed.exchange(true, std::memory_order_relaxed)) {
            const qint64 now = self->_context.watchdog->now();
            self->_gateClosedAtMs.store(now, std::memory_order_relaxed);
            self->_gateExcusedToMs = now;
            self->_context.post([self]() { self->_head.requestKeyframe(); });
        }
    } else {
        self->_overruns.store(0, std::memory_order_relaxed);
    }
    if (!self->_gateClosed.load(std::memory_order_relaxed)) {
        return GST_PAD_PROBE_OK;
    }
    if (buffer && GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)) {
        const qint64 now = self->_context.watchdog->now();
        if ((now - self->_gateClosedAtMs.load(std::memory_order_relaxed)) < kMaxKeyframeWait.count()) {
            (void) self->_framesDropped.fetch_add(1, std::memory_order_relaxed);
            // The gate's time is not the decoder's: with the shortest stream timeout the decoder counts as stalled
            // after as long as the gate may stay closed.
            self->_context.watchdog->pauseSinkClock(now - std::exchange(self->_gateExcusedToMs, now));
            return GST_PAD_PROBE_DROP;
        }
        // Told once at a level that shows: the same holds for every later request to this stream's sender.
        if (!self->_gateTimeoutWarned.exchange(true, std::memory_order_relaxed)) {
            qCWarning(GstVideoReceiverLog) << "No keyframe within" << kMaxKeyframeWait.count()
                                           << "ms of the request that followed a dropped frame: the picture goes on "
                                              "without one. The stream's sender may not take keyframe requests."
                                           << self->_context.redactedUri;
        } else {
            qCDebug(GstVideoReceiverLog) << "No keyframe within" << kMaxKeyframeWait.count() << "ms of the request" << self->_context.redactedUri;
        }
    }
    self->_gateClosed.store(false, std::memory_order_relaxed);
    return GST_PAD_PROBE_OK;
}

GstPadProbeReturn DecodingBranch::_sinkProbe(GstPad* /*pad*/, GstPadProbeInfo* /*info*/, gpointer data)
{
    auto* const self = static_cast<DecodingBranch*>(data);
    StreamWatchdog& watchdog = *self->_context.watchdog;
    if (watchdog.noteSinkFrame(watchdog.now())) {
        const quint64 insertion = self->_insertions.load(std::memory_order_relaxed);
        self->_context.post([self, insertion]() { self->_onFirstFrame(insertion); });
    }
    return GST_PAD_PROBE_OK;
}

void DecodingBranch::_onDecoderPadAdded(GstElement* decoder, GstPad* pad, gpointer data)
{
    auto* const self = static_cast<DecodingBranch*>(data);

    // Runs on a streaming thread; the pipeline is only changed on the worker.
    self->_context.post(GStreamer::holdPadUntilLinked(pad, [self, padDecoder = GStreamer::shareObject(decoder)](GstPad* newPad) {
        if (padDecoder.get() == self->_decoder.get()) {
            self->_linkDecoderPad(newPad);
        }
    }));
}

void DecodingBranch::_onDecoderElementAdded(GstBin* decodebin, GstBin* /*subBin*/, GstElement* element, gpointer data)
{
    // A message can outlive the decoder that held its source, which leaves nothing to blame it on but its own mark.
    GStreamer::markBranch(element, GStreamer::PipelineBranch::Decoding);

    GstElementFactory* factory = gst_element_get_factory(element);
    if (!factory || !gst_element_factory_list_is_type(factory, GST_ELEMENT_FACTORY_TYPE_DECODER)) {
        return;
    }

    // Live streams: once a frame is late, a QoS event has the videodecoder base class drop the frames due before the
    // time it names. Turned off here, before the decoder sees data, for each decoder decodebin3 plugs, later swaps
    // included. That stops the base class only: avdec and amcvideodec act on the event's deadline themselves, and it
    // is the sink bin, which keeps its sink's QoS off, that sends them none.
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(element), "qos")) {
        g_object_set(element, "qos", FALSE, nullptr);
    }
    // A decoder takes a source that isn't live (tcp://) for a file, and trades delay for throughput.
    const bool live = fedByLiveSource(GST_ELEMENT(decodebin));
    if (!live) {
        decodeWithoutDelay(element);
    }
    const bool singleThread = GStreamer::avoidHevcWavefrontDeadlock(element);
    auto* const self = static_cast<DecodingBranch*>(data);
    // After decodeWithoutDelay(), whose slice threads the user's frame threads replace. Not for a decoder kept on one
    // thread.
    const int frameThreads = singleThread ? 0 : decodeOnFrameThreads(element, self->_softwareDecoderThreads);

    qCDebug(GstVideoReceiverLog).noquote() << "Decodebin3 selected" << GStreamer::describeDecoderFactory(factory) << "- QoS disabled"
                                           << ((live || (frameThreads > 0)) ? "" : "- set to decode without delay, as the source isn't live")
                                           << (singleThread ? "- on one thread, as this FFmpeg's HEVC slice threads can deadlock" : "")
                                           << ((frameThreads > 0) ? QStringLiteral("- on %1 frame threads").arg(frameThreads) : QString());
    const QString name = QString::fromUtf8(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory)));
    if (GStreamer::decoderFamilyForFactory(name.toUtf8().constData()) == VideoDecoderOption::VideoToolbox) {
        // vtdec holds back 16 frames of any H.265 stream up to 4K, half a second at 30 frames per second.
        GStreamer::drainAfterEachH265Frame(element, /*assumeInOrder=*/self->_lowLatency);
    }
    const bool hardware = GStreamer::isHardwareDecoderFactory(factory);

    self->_context.post([self, name, hardware, decoder = GStreamer::shareObject(GST_ELEMENT(decodebin)), plugged = GStreamer::shareObject(element)]() {
        // A decodebin3 taken out meanwhile has no decoder left to name.
        if (decoder.get() != self->_decoder.get()) {
            return;
        }
        self->_hardwareDecoder = hardware;
        self->_pluggedDecoder = plugged;
        self->_setDecoderName(name);
    });
}
