#include "GstVideoReceiverPipelineTest.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <utility>

#include <gst/base/gstbasesink.h>
#include <gst/pbutils/missing-plugins.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QRegularExpression>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoSink>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QUdpSocket>

#include "Fixtures/RAIIFixtures.h"
#include "GStreamerDecoderRanks.h"
#include "GstScoped.h"
#include "HwBuffers/HwBuffers.h"
#include "MockVideoStreamServer.h"
#include "VideoDecoderOptions.h"

#if defined(QGC_HAS_ANY_GPU_PATH)
#include <QtCore/QLoggingCategory>

#include "GstContextBridgeBase.h"
#include "GstHwPathRegistry.h"
#include "QGCRhiCapture.h"
#endif

namespace {

using GstReceiverTest::branchHead;
using GstReceiverTest::kFrameHeight;
using GstReceiverTest::kFrameWidth;
using GstReceiverTest::kRecordFrames;
using GstReceiverTest::loopbackUri;
using GstReceiverTest::ManualReceiver;
using GstReceiverTest::Receiver;
using GstReceiverTest::State;
using GstReceiverTest::udpListenUri;
using GstTest::kStubDecoderName;

#if defined(QGC_HAS_ANY_GPU_PATH)
Q_LOGGING_CATEGORY(LostDeviceBridgeLog, "Video.GStreamer.Test.LostDeviceBridge")

constexpr const char* kLostDeviceContextTypes[] = {"qgc.test.lost-device"};

/// A context bridge whose device was reported removed, and which gets no other.
class LostDeviceBridge final : public GstContextBridgeBase
{
public:
    LostDeviceBridge()
        : GstContextBridgeBase("Test", kLostDeviceContextTypes, &LostDeviceBridgeLog)
    {
        noteDeviceRemoved();
    }

private:
    bool primeLocked() override { return retryLater(); }

    GstObject* refObject(const char* /*contextType*/) override { return nullptr; }

    GstContext* buildContext(const char* /*contextType*/, GstObject* /*object*/) override { return nullptr; }

    void clearLocked() override {}
};
#endif

/// Has decodebin3 plug the stub decoder before any other, until destroyed. Ranked through the rank applier, so that
/// NONE is the rank a later decoder option restores.
class StubDecoderRegistration
{
public:
    explicit StubDecoderRegistration(GstTest::StubDecoderFailure failure = GstTest::StubDecoderFailure::None)
        : _registered(GstTest::registerStubDecoder(failure) && GStreamer::DecoderRankApplier::instance().setRank(gst_registry_get(), kStubDecoderName, GST_RANK_PRIMARY + 100))
    {}

    ~StubDecoderRegistration() { (void) GStreamer::DecoderRankApplier::instance().setRank(gst_registry_get(), kStubDecoderName, GST_RANK_NONE); }

    StubDecoderRegistration(const StubDecoderRegistration&) = delete;
    StubDecoderRegistration& operator=(const StubDecoderRegistration&) = delete;

    bool registered() const { return _registered; }

private:
    const bool _registered;
};

/// What the display queue is given once armed: a stream without keyframes, and without a mark that is not the
/// scenario's, in which the queue overran once. The overrun leaked a frame if so set, and upstream lost one a few
/// buffers later if so set.
struct DisplayQueueScenario
{
    bool leak = false;
    bool upstreamLoss = false;
    std::atomic<bool> armed = false;
    // Set once the queue has been given all of the above.
    std::atomic<bool> played = false;
    // Set by the first buffer the keyframe gate lets through.
    std::atomic<bool> gateOpen = false;
    // The buffers the gate let through.
    std::atomic<int> gated = 0;
    // The longest stretch of the armed stream that the gate kept from the decoder.
    std::atomic<GstClockTime> longestGap = 0;
    // Each is used by one streaming thread only.
    int buffersSinceOverrun = -1;
    GstClockTime lastGatedPts = GST_CLOCK_TIME_NONE;
};

GstPadProbeReturn displayQueueScenarioProbe(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    DisplayQueueScenario& scenario = **static_cast<std::shared_ptr<DisplayQueueScenario>*>(data);
    if (!scenario.armed.load()) {
        return GST_PAD_PROBE_OK;
    }
    // The tee shares its buffer with the recording branch.
    GstBuffer* const buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
    // Upstream marks the buffer after a packet that a loaded host lost, or had too late.
    GST_BUFFER_FLAG_UNSET(buffer, GST_BUFFER_FLAG_DISCONT);
    if (scenario.played.load()) {
        return GST_PAD_PROBE_OK;
    }

    if (scenario.buffersSinceOverrun >= 0) {
        // As upstream marks the buffer after a loss ahead of the tee.
        constexpr int kBuffersToUpstreamLoss = 3;
        if (++scenario.buffersSinceOverrun == kBuffersToUpstreamLoss) {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DISCONT);
            scenario.played.store(true);
        }
        return GST_PAD_PROBE_OK;
    }

    // The gate sees the buffer after an overrun next, as it does this one once the queue holds no other.
    const GStreamer::GstElementPtr queue = GStreamer::adoptElement(gst_pad_get_parent_element(pad));
    guint queued = 0;
    g_object_get(queue.get(), "current-level-buffers", &queued, nullptr);
    if (queued > 0) {
        return GST_PAD_PROBE_OK;
    }
    g_signal_emit_by_name(queue.get(), "overrun");
    // The mark a leak leaves on the buffer after it.
    if (scenario.leak) {
        GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DISCONT);
    }
    scenario.buffersSinceOverrun = 0;
    scenario.played.store(!scenario.upstreamLoss);
    return GST_PAD_PROBE_OK;
}

/// Sees the buffers the keyframe gate lets through.
GstPadProbeReturn gatedStreamProbe([[maybe_unused]] GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    DisplayQueueScenario& scenario = **static_cast<std::shared_ptr<DisplayQueueScenario>*>(data);
    scenario.gateOpen.store(true);
    (void) scenario.gated.fetch_add(1);
    const GstClockTime pts = GST_BUFFER_PTS(GST_PAD_PROBE_INFO_BUFFER(info));
    if (!GST_CLOCK_TIME_IS_VALID(pts)) {
        return GST_PAD_PROBE_OK;
    }
    if (scenario.armed.load() && GST_CLOCK_TIME_IS_VALID(scenario.lastGatedPts) && (pts > scenario.lastGatedPts)) {
        scenario.longestGap.store(std::max(scenario.longestGap.load(), pts - scenario.lastGatedPts));
    }
    scenario.lastGatedPts = pts;
    return GST_PAD_PROBE_OK;
}

/// Has @p receiver's display queue take its input through @p scenario, which alone decides what the keyframe gate
/// sees from here on: the queue itself no longer overruns or leaks, however slowly this host decodes, and a gate
/// that a frame leaked while the decoder started had closed is open again.
bool stageDisplayQueue(GstVideoReceiver* receiver, const std::shared_ptr<DisplayQueueScenario>& scenario)
{
    const auto addProbe = [&scenario](GstPad* pad, GstPadProbeCallback probe) {
        return pad && gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, probe, new std::shared_ptr<DisplayQueueScenario>(scenario), [](gpointer data) {
                   delete static_cast<std::shared_ptr<DisplayQueueScenario>*>(data);
               });
    };
    bool staged = false;
    (void) GstVideoReceiverTestBase::runOnPipeline(receiver, [&staged, &addProbe](GstElement* pipeline) {
        const GStreamer::GstElementPtr queue = branchHead(pipeline, GStreamer::PipelineBranch::Decoding, "queue");
        if (!queue) {
            return;
        }
        g_object_set(queue.get(), "max-size-buffers", 0U, nullptr);
        const GStreamer::GstPadPtr sink = GStreamer::adoptPad(gst_element_get_static_pad(queue.get(), "sink"));
        const GStreamer::GstPadPtr src = GStreamer::adoptPad(gst_element_get_static_pad(queue.get(), "src"));
        // The gate is a probe on the queue's source pad, so its peer sees what the gate let through.
        const GStreamer::GstPadPtr gated = GStreamer::adoptPad(src ? gst_pad_get_peer(src.get()) : nullptr);
        staged = addProbe(sink.get(), displayQueueScenarioProbe) && addProbe(gated.get(), gatedStreamProbe);
    });
    return staged && QTest::qWaitFor([&scenario]() { return scenario->gateOpen.load(); }, TestTimeout::mediumMs());
}

/// Marks a buffer twice a second as the display queue does after it leaked a frame, as on a host too busy to keep up.
GstPadProbeReturn leakingQueueProbe(GstPad* pad, GstPadProbeInfo* info, gpointer data)
{
    constexpr int kBuffersPerLeak = GstReceiverTest::kFrameRate / 2;
    if ((++*static_cast<int*>(data) % kBuffersPerLeak) != 0) {
        return GST_PAD_PROBE_OK;
    }
    // The tee shares its buffer with the recording branch.
    GstBuffer* const buffer = gst_buffer_make_writable(GST_PAD_PROBE_INFO_BUFFER(info));
    GST_PAD_PROBE_INFO_DATA(info) = buffer;
    GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DISCONT);
    const GStreamer::GstElementPtr queue = GStreamer::adoptElement(gst_pad_get_parent_element(pad));
    g_signal_emit_by_name(queue.get(), "overrun");
    return GST_PAD_PROBE_OK;
}

/// Buffer probe that fails the push with not-negotiated and posts nothing, as qtmux does for a caps change it refuses
/// and a decoder for an output format it can't negotiate.
GstPadProbeReturn refuseBufferSilently([[maybe_unused]] GstPad* pad, GstPadProbeInfo* info, [[maybe_unused]] gpointer data)
{
    gst_buffer_unref(GST_PAD_PROBE_INFO_BUFFER(info));
    GST_PAD_PROBE_INFO_FLOW_RETURN(info) = GST_FLOW_NOT_NEGOTIATED;
    return GST_PAD_PROBE_HANDLED;
}

}  // namespace

void GstVideoReceiverPipelineTest::_testStreamingStatesAndDisplay()
{
    Receiver stream;
    QCOMPARE(stream.receiver->state(), State::Stopped);
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());

    // Every state on the way, each once, and streaming while Streaming.
    QCOMPARE(stream.stateSpy.count(), 2);
    QCOMPARE(stream.stateSpy.at(0).constFirst().value<State>(), State::Connecting);
    QCOMPARE(stream.stateSpy.at(1).constFirst().value<State>(), State::Streaming);
    QVERIFY(stream.receiver->streaming());

    // The QVideoSink's size, so it is the displayed one.
    QVERIFY_SIGNAL_COUNT_WAIT(stream.sizeSpy, 1, TestTimeout::mediumMs());
    QCOMPARE(stream.receiver->videoSize(), QSize(kFrameWidth, kFrameHeight));
    QVERIFY_TRUE_WAIT(!stream.receiver->decoderName().isEmpty(), TestTimeout::mediumMs());

    const quint16 port = stream.udpPort();
    stream.receiver->setActive(false);
    QVERIFY(stream.waitForState(State::Stopped));
    QVERIFY_TRUE_WAIT(!stream.receiver->decoding(), TestTimeout::shortMs());
    QVERIFY(!stream.receiver->streaming());
    QVERIFY(stream.errorSpy.isEmpty());

    QUdpSocket rebind;
    QVERIFY2(rebind.bind(QHostAddress::LocalHost, port, QAbstractSocket::DontShareAddress), "Stopped receiver still holds its UDP port");
}

void GstVideoReceiverPipelineTest::_testStaticSourcePadWaitsForData()
{
    // udp265 exposes its source pad before any data arrives, which alone isn't streaming.
    Receiver stream(loopbackUri(QLatin1StringView("udp265"), 0));
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Connecting));
    QVERIFY(!stream.stateSpy.contains(QVariantList{QVariant::fromValue(State::Streaming)}));
    QVERIFY(!stream.receiver->streaming());
}

void GstVideoReceiverPipelineTest::_testDecodesMockLinkStreams_data()
{
    QTest::addColumn<int>("streamType");

    using StreamType = MockVideoStreamServer::StreamType;
    QTest::newRow("rtp h264 udp") << int(StreamType::RtpUdpH264);
    QTest::newRow("rtp h265 udp") << int(StreamType::RtpUdpH265);
    QTest::newRow("mpeg-ts udp") << int(StreamType::MpegTsUdp);
    QTest::newRow("mpeg-ts tcp") << int(StreamType::MpegTsTcp);
#ifdef QGC_GST_RTSP_SERVER
    QTest::newRow("rtsp") << int(StreamType::RtspH264);
    QTest::newRow("rtsp h265") << int(StreamType::RtspH265);
#endif
}

void GstVideoReceiverPipelineTest::_testDecodesMockLinkStreams()
{
    QFETCH(int, streamType);

    using StreamType = MockVideoStreamServer::StreamType;
    const auto type = static_cast<StreamType>(streamType);
    if (!MockVideoStreamServer::isStreamTypeAvailable(type)) {
        QSKIP("This GStreamer install lacks the stream type's encoder or muxer");
    }

    // The rows cover the stream paths, not decoder choice. CI's macOS VMs can't hardware-decode H.265, and
    // decodebin3 doesn't fall back from a hardware decoder that fails to start. Outlives the receiver.
    const GstTest::DecoderRankSnapshot decoderRanks;
    GStreamer::setCodecPriorities(VideoDecoderOption::Software);

    // Servers listen on a free port; for UDP the receiver does, and the server sends to it.
    MockVideoStreamServer server;
    const bool receiverListens = (type == StreamType::RtpUdpH264) || (type == StreamType::RtpUdpH265) || (type == StreamType::MpegTsUdp);
    QString uri;
    if (receiverListens) {
        const QLatin1StringView scheme = (type == StreamType::RtpUdpH264) ? QLatin1StringView("udp")
            : (type == StreamType::RtpUdpH265)
            ? QLatin1StringView("udp265")
            : QLatin1StringView("mpegts");
        uri = loopbackUri(scheme, 0);
    } else {
        QVERIFY(server.start(type, QStringLiteral("127.0.0.1"), 0));
        uri = server.servedUri();
        // As in QtMultimediaVideoReceiverStreamTest: a gst-rtsp-server defect, seen on a loaded macOS host.
        ignoreLogMessage("Video.GStreamer.GStreamerLogging", QtWarningMsg, QRegularExpression(QStringLiteral("poll\\(2\\) failed due to: Bad file descriptor")));
    }

    // The frame rate below is measured over a fifth of a second rather than a whole one.
    Receiver stream(GstReceiverTimings{.watchdogInterval = std::chrono::milliseconds(200)}, uri);
    QElapsedTimer elapsed;
    elapsed.start();
    stream.receiver->setActive(true);
    if (receiverListens) {
        // Connecting lasts until the server sends. A server that already does can take the receiver on to
        // Streaming before this thread sees Connecting.
        QVERIFY(stream.waitForState(State::Connecting));
        QVERIFY(server.start(type, QStringLiteral("127.0.0.1"), stream.udpPort()));
    }
    QVERIFY(stream.waitForState(State::Streaming));
    const qint64 streamingMs = elapsed.elapsed();
    QVERIFY(stream.display());
    const qint64 decodingMs = elapsed.elapsed();
    // Shown at the stream's 30 frames a second, not merely decoded: a sink that takes every frame for late shows one
    // a second, which reads as 5 a second in the measurement that frame falls into.
    const bool shown = UnitTest::waitForCondition(
        [&stream] {
            const VideoStreamStats stats = stream.receiver->stats();
            return stats.valid && (stats.fps > 10.0);
        },
        TestTimeout::longDuration(), u"frame rate");
    // What the row measured, told with any failure of it: one that cleanup() raises for a warning as well.
    const VideoStreamStats stats = stream.receiver->stats();
    const QString measured =
        QStringLiteral(
            "%1: streaming after %2 ms, decoding after %3 ms, measured after %4 ms: %5 frames a second, "
            "%6 dropped, %7 kbit/s, a keyframe every %8 ms, latency %9 ms, decoder %10 restarted %11 times")
            .arg(QLatin1StringView(QTest::currentDataTag()))
            .arg(streamingMs)
            .arg(decodingMs)
            .arg(elapsed.elapsed())
            .arg(stats.fps)
            .arg(stats.framesDropped)
            .arg(stats.bitrateKbps)
            .arg(stats.keyframeIntervalMs)
            .arg(stats.latencyMs)
            .arg(stats.decoder)
            .arg(stats.decoderRestarts);
    TEST_DEBUG(measured);
    QVERIFY2(shown, qPrintable(measured));
    QVERIFY(stream.receiver->videoSize().isValid());
}

void GstVideoReceiverPipelineTest::_testRtspAudioPlaysBesideVideo()
{
    using StreamType = MockVideoStreamServer::StreamType;
    if (!MockVideoStreamServer::isStreamTypeAvailable(StreamType::RtspH264Audio)) {
        QSKIP("This GStreamer install lacks gst-rtsp-server, an H.264 encoder or audiotestsrc");
    }
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample", "autoaudiosink");

    const GstTest::DecoderRankSnapshot decoderRanks;
    GStreamer::setCodecPriorities(VideoDecoderOption::Software);

    MockVideoStreamServer server;
    QVERIFY(server.start(StreamType::RtspH264Audio, QStringLiteral("127.0.0.1"), 0));
    // As in _testDecodesMockLinkStreams: a gst-rtsp-server defect, seen on a loaded macOS host.
    ignoreLogMessage("Video.GStreamer.GStreamerLogging", QtWarningMsg, QRegularExpression(QStringLiteral("poll\\(2\\) failed due to: Bad file descriptor")));
    // A host without an audio device or sound server: the sink that autoaudiosink tries warns, the audio stops and the
    // video goes on, which the test checks below.
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("GStreamer warning: .*autoaudiosink\\d*-actual-sink")));
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("The audio of .* stops, the video goes on")));

    // Outlives the receiver, whose pipeline holds the probe counting into it.
    std::atomic<int> audioBuffers{0};
    Receiver stream(server.servedUri());
    VideoReceiver::Config config = stream.receiver->config();
    config.audio = true;
    stream.receiver->setConfig(config);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Streaming));
    QVERIFY(stream.display());

    // The decoded audio reaches the player's audioconvert, in a bin of the audio branch.
    bool probed = false;
    const auto probeAudio = [&audioBuffers, &probed](GstElement* pipeline) {
        const GStreamer::GstElementPtr convert = GstTest::findByFactory(pipeline, "audioconvert");
        if (!convert || (GStreamer::branchOf(GST_OBJECT(convert.get())) != GStreamer::PipelineBranch::Audio)) {
            return;
        }
        const GStreamer::GstPadPtr sink = GStreamer::adoptPad(gst_element_get_static_pad(convert.get(), "sink"));
        probed = (gst_pad_add_probe(sink.get(), GST_PAD_PROBE_TYPE_BUFFER, GstTest::countBuffers, &audioBuffers, nullptr) != 0);
    };
    QVERIFY(UnitTest::waitForCondition(
        [&stream, &probeAudio, &probed] {
            (void) GstVideoReceiverTestBase::runOnPipeline(stream.receiver.get(), probeAudio);
            return probed;
        },
        TestTimeout::mediumDuration(), u"audio player"));
    QVERIFY_TRUE_WAIT(audioBuffers.load() > 0, TestTimeout::mediumMs());

    // The video plays on.
    QVERIFY_TRUE_WAIT(stream.receiver->stats().valid && (stream.receiver->stats().fps > 10.0), TestTimeout::longMs());
    QCOMPARE(stream.receiver->state(), State::Streaming);
    QVERIFY(stream.errorSpy.isEmpty());
}

void GstVideoReceiverPipelineTest::_testConfigChangeRestarts()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    const GStreamer::GstElementPtr first = stream.pipeline();

    // Live: no restart.
    VideoReceiver::Config config = stream.receiver->config();
    config.autoReconnect = !config.autoReconnect;
    stream.receiver->setConfig(config);
    QCOMPARE(stream.pipeline().get(), first.get());
    QCOMPARE(stream.receiver->state(), State::Streaming);

    // Anything else applies to a new pipeline at once.
    stream.stateSpy.clear();
    config.lowLatency = !config.lowLatency;
    stream.receiver->setConfig(config);
    QVERIFY(stream.resumeSending());
    QVERIFY(stream.pipeline().get() != first.get());
    QCOMPARE(stream.stateSpy.constFirst().constFirst().value<State>(), State::Connecting);
    QVERIFY(stream.errorSpy.isEmpty());

    // An empty URI stops the stream until one is set again.
    config.uri.clear();
    stream.receiver->setConfig(config);
    QVERIFY(stream.waitForState(State::Stopped));
    config.uri = udpListenUri();
    stream.receiver->setConfig(config);
    QVERIFY(stream.resumeSending());
}

void GstVideoReceiverPipelineTest::_testOutputDetachKeepsPipeline()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    QVERIFY_TRUE_WAIT(!stream.receiver->decoderName().isEmpty(), TestTimeout::mediumMs());
    const GStreamer::GstElementPtr pipeline = stream.pipeline();
    stream.stateSpy.clear();

    stream.receiver->setVideoOutput(nullptr);
    QVERIFY_TRUE_WAIT(!stream.receiver->decoding(), TestTimeout::mediumMs());
    QVERIFY2(stream.receiver->decoderName().isEmpty(), "The decoder that was taken out is still named");

    // A destroyed output detaches too; a new one shows the stream again.
    auto* const replacement = new QQuickVideoOutput(stream.window.contentItem());
    replacement->setSize(QSizeF(kFrameWidth, kFrameHeight));
    stream.receiver->setVideoOutput(replacement);
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(replacement->videoSink()->videoFrame().isValid(), TestTimeout::mediumMs());
    delete replacement;
    QCOMPARE(stream.receiver->videoOutput(), nullptr);
    QVERIFY_TRUE_WAIT(!stream.receiver->decoding(), TestTimeout::mediumMs());

    QVERIFY(stream.display());
    QVERIFY_TRUE_WAIT(!stream.receiver->decoderName().isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(stream.pipeline().get(), pipeline.get());
    QVERIFY2(stream.stateSpy.isEmpty(), "Changing the output restarted the stream");
}

void GstVideoReceiverPipelineTest::_testRestartRebuildsVideoSink()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    const GStreamer::GstElementPtr firstSink = GStreamer::adoptElement(GST_ELEMENT(gst_object_ref(displaySink(stream.receiver.get()))));
    const GStreamer::GstElementPtr firstPipeline = stream.pipeline();

    stream.receiver->restart();
    QVERIFY(displaySink(stream.receiver.get()) != firstSink.get());
    QVERIFY(stream.resumeSending());
    QVERIFY(stream.pipeline().get() != firstPipeline.get());
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::mediumMs());
    // Only the receiver's ref and this one were ever taken on the replaced sink; the pipeline let go of it.
    QCOMPARE(GST_OBJECT_REFCOUNT_VALUE(firstSink.get()), 1);
}

void GstVideoReceiverPipelineTest::_testDecoderQosDisabled()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());

    // The decoders decodebin3 plugged, inspected on the worker that owns the pipeline.
    int decoders = 0;
    QStringList qosEnabled;
    QVERIFY(runOnPipeline(stream.receiver.get(), [&decoders, &qosEnabled](GstElement* pipeline) {
        for (const GStreamer::GstElementPtr& element : GstTest::childElements(GST_BIN(pipeline), /*recurse=*/true)) {
            GstElementFactory* const factory = gst_element_get_factory(element.get());
            if (!factory || !gst_element_factory_list_is_type(factory, GST_ELEMENT_FACTORY_TYPE_DECODER) ||
                !g_object_class_find_property(G_OBJECT_GET_CLASS(element.get()), "qos")) {
                continue;
            }
            ++decoders;
            gboolean qos = TRUE;
            g_object_get(element.get(), "qos", &qos, nullptr);
            if (qos) {
                qosEnabled.append(QString::fromUtf8(GST_OBJECT_NAME(element.get())));
            }
        }
    }));
    QVERIFY(decoders > 0);
    QVERIFY2(qosEnabled.isEmpty(), qPrintable(qosEnabled.join(u',')));
}

void GstVideoReceiverPipelineTest::_testDecoderDecodesVideoStreamsOnly()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());

    // decodebin3 asks, for each stream of a collection, whether to decode it (1) or not (0); -1 leaves it the choice.
    gint video = -1;
    gint audio = -1;
    QVERIFY(runOnPipeline(stream.receiver.get(), [&video, &audio](GstElement* pipeline) {
        const GStreamer::GstElementPtr decoder = GstTest::findByFactory(pipeline, "decodebin3");
        if (!decoder) {
            return;
        }
        const GStreamer::GstObjectPtr collection = GStreamer::adoptObject(GST_OBJECT_CAST(gst_stream_collection_new("test")));
        const auto selected = [&decoder, &collection](GstStreamType type) {
            const GStreamer::GstObjectPtr candidate = GStreamer::adoptObject(GST_OBJECT_CAST(gst_stream_new(nullptr, nullptr, type, GST_STREAM_FLAG_NONE)));
            gint answer = -1;
            g_signal_emit_by_name(decoder.get(), "select-stream", collection.get(), candidate.get(), &answer);
            return answer;
        };
        video = selected(GST_STREAM_TYPE_VIDEO);
        audio = selected(GST_STREAM_TYPE_AUDIO);
    }));
    QCOMPARE(video, 1);
    QCOMPARE(audio, 0);
}

void GstVideoReceiverPipelineTest::_testDecoderThreads_data()
{
    QTest::addColumn<int>("streamType");
    QTest::addColumn<int>("softwareDecoderThreads");
    QTest::addColumn<QString>("threadType");
    QTest::addColumn<int>("maxThreads");

    using StreamType = MockVideoStreamServer::StreamType;
    // Behind a live source libav picks slice threads by itself, so its setting is left alone.
    QTest::newRow("mpeg-ts udp is live") << int(StreamType::MpegTsUdp) << 1 << QStringLiteral("auto") << 0;
    // tcpclientsrc isn't live: left alone, libav would add frame threads, each of which holds a frame back.
    QTest::newRow("mpeg-ts tcp is not live") << int(StreamType::MpegTsTcp) << 1 << QStringLiteral("slice") << 0;
    // Frame threads are the user's to ask for, behind either source, and four at most.
    QTest::newRow("two frame threads") << int(StreamType::MpegTsUdp) << 2 << QStringLiteral("frame") << 2;
    QTest::newRow("frame threads capped at four") << int(StreamType::MpegTsTcp) << 9 << QStringLiteral("frame") << 4;
}

void GstVideoReceiverPipelineTest::_testDecoderThreads()
{
    QFETCH(int, streamType);
    QFETCH(int, softwareDecoderThreads);
    QFETCH(QString, threadType);
    QFETCH(int, maxThreads);

    const auto type = static_cast<MockVideoStreamServer::StreamType>(streamType);
    if (!MockVideoStreamServer::isStreamTypeAvailable(type)) {
        QSKIP("This GStreamer install lacks the stream type's encoder or muxer");
    }
    GSTTEST_SKIP_UNLESS_FACTORIES("avdec_h264");
    // libav's decoder on every host. Outlives the receiver.
    const GstTest::DecoderRankSnapshot decoderRanks;
    GStreamer::setCodecPriorities(VideoDecoderOption::Software);

    MockVideoStreamServer server;
    const bool receiverListens = (type == MockVideoStreamServer::StreamType::MpegTsUdp);
    if (!receiverListens) {
        QVERIFY(server.start(type, QStringLiteral("127.0.0.1"), 0));
    }
    Receiver stream(receiverListens ? loopbackUri(QLatin1StringView("mpegts"), 0) : server.servedUri());
    VideoReceiver::Config config = stream.receiver->config();
    config.softwareDecoderThreads = softwareDecoderThreads;
    stream.receiver->setConfig(config);
    stream.receiver->setActive(true);
    if (receiverListens) {
        QVERIFY(stream.waitForState(State::Connecting));
        QVERIFY(server.start(type, QStringLiteral("127.0.0.1"), stream.udpPort()));
    }
    QVERIFY(stream.waitForState(State::Streaming));
    QVERIFY(stream.display());
    QCOMPARE(stream.receiver->decoderName(), QStringLiteral("avdec_h264"));

    QString decoderThreadType;
    int decoderMaxThreads = -1;
    QVERIFY(runOnPipeline(stream.receiver.get(), [&decoderThreadType, &decoderMaxThreads](GstElement* pipeline) {
        const GStreamer::GstElementPtr decoder = GstTest::findByFactory(pipeline, "avdec_h264");
        GParamSpec* const spec = decoder ? g_object_class_find_property(G_OBJECT_GET_CLASS(decoder.get()), "thread-type") : nullptr;
        if (!spec || !G_IS_PARAM_SPEC_FLAGS(spec)) {
            return;
        }
        guint flags = 0;
        g_object_get(decoder.get(), "thread-type", &flags, "max-threads", &decoderMaxThreads, nullptr);
        if (const GFlagsValue* const value = g_flags_get_first_value(G_PARAM_SPEC_FLAGS(spec)->flags_class, flags)) {
            decoderThreadType = QString::fromLatin1(value->value_nick);
        }
    }));
    QCOMPARE(decoderThreadType, threadType);
    QCOMPARE(decoderMaxThreads, maxThreads);
}

void GstVideoReceiverPipelineTest::_testDisplaySinkHasLatencyOnceLinked()
{
    // No LATENCY message follows the link: the stub decoder posts none, and the sink gets no frame to post one for.
    const StubDecoderRegistration stubDecoder;
    QVERIFY(stubDecoder.registered());

    // Nor does the watchdog replace the decoder that shows nothing, which would link the sink anew.
    Receiver stream(udpListenUri(), /*autoReconnect=*/false, std::chrono::minutes{1});
    stream.window.show();
    stream.receiver->setVideoOutput(stream.output);
    QVERIFY(stream.startStreaming());
    QVERIFY_TRUE_WAIT(stream.receiver->decoderName() == QLatin1StringView(kStubDecoderName), TestTimeout::mediumMs());

    // Synced to the clock, the sink shows a frame its latency after the frame's time. With none it would take the
    // first frames, which the jitter buffer alone held for its latency, for late ones and drop them.
    const auto sinkLatencyMs = [&stream] {
        const GStreamer::GstElementPtr sink = displayVideoSink(stream.receiver.get());
        return sink ? GST_TIME_AS_MSECONDS(gst_base_sink_get_latency(GST_BASE_SINK(sink.get()))) : guint64(0);
    };
    QVERIFY_TRUE_WAIT(sinkLatencyMs() >= static_cast<guint64>(stream.receiver->config().rtpJitterLatencyMs), TestTimeout::mediumMs());
}

void GstVideoReceiverPipelineTest::_testFailingHardwareDecoderGivesWayToTheNext_data()
{
    QTest::addColumn<int>("failure");

    QTest::newRow("fails at its first frame") << int(GstTest::StubDecoderFailure::AtFirstFrame);
    // As VideoToolbox's hardware decoder in a VM without one: it has not taken the stream's caps when it fails.
    QTest::newRow("refuses the stream's caps") << int(GstTest::StubDecoderFailure::AtCaps);
    // As VideoToolbox's decoder at times after it failed so: its output thread goes on waiting for frames.
    QTest::newRow("doesn't stop unless flushed") << int(GstTest::StubDecoderFailure::AtStop);
}

void GstVideoReceiverPipelineTest::_testFailingHardwareDecoderGivesWayToTheNext()
{
    QFETCH(int, failure);

    GSTTEST_SKIP_UNLESS_FACTORIES("avdec_h264");
    // Without the host's hardware decoders, so the decoder ranked after the failing one is the same everywhere.
    const GstTest::DecoderRankSnapshot decoderRanks;
    GStreamer::setCodecPriorities(VideoDecoderOption::Software);
    const StubDecoderRegistration failingDecoder(static_cast<GstTest::StubDecoderFailure>(failure));
    QVERIFY(failingDecoder.registered());

    // The failure as GStreamer logs it and as the session reports it: for the first decoder and for its replacement.
    ignoreLogMessage("Video.GStreamer.GStreamerAPI", QtWarningMsg, QRegularExpression(QStringLiteral("Simulated hardware decoder failure")));
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Decoder error from .*Simulated hardware decoder failure")));
    // GStreamer's own warning, seen on a macOS CI host when decodebin3 swapped the decoder at the first frame.
    ignoreLogMessage("Video.GStreamer.GStreamerLogging", QtWarningMsg, QRegularExpression(QStringLiteral("Sticky event misordering, got 'segment' before 'caps'")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("^The hardware decoder \"%1\" brought no frame").arg(QLatin1StringView(kStubDecoderName))));

    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    verifyExpectedLogMessage();
    QCOMPARE(stream.receiver->decoderName(), QStringLiteral("avdec_h264"));
    QCOMPARE(stream.receiver->state(), State::Streaming);
    QVERIFY(stream.errorSpy.isEmpty());
}

void GstVideoReceiverPipelineTest::_testSilentHardwareDecoderGivesWayAfterOneStall_data()
{
    QTest::addColumn<bool>("leaking");

    QTest::newRow("steady stream") << false;
    // Each leak keeps the stream from the decoder until the next keyframe, which must not give it all its time again.
    QTest::newRow("display queue leaks frames") << true;
}

void GstVideoReceiverPipelineTest::_testSilentHardwareDecoderGivesWayAfterOneStall()
{
    QFETCH(bool, leaking);

    GSTTEST_SKIP_UNLESS_FACTORIES("avdec_h264");
    // Without the host's hardware decoders, so the decoder ranked after the silent one is the same everywhere.
    const GstTest::DecoderRankSnapshot decoderRanks;
    GStreamer::setCodecPriorities(VideoDecoderOption::Software);
    const StubDecoderRegistration silentDecoder;
    QVERIFY(silentDecoder.registered());

    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("^The hardware decoder \"%1\" brought no frame").arg(QLatin1StringView(kStubDecoderName))));

    // The decoder got the stream's keyframes and showed nothing for twice the stream's timeout. It isn't given
    // as long again: the first decoder to replace it is the next one.
    Receiver stream(udpListenUri(), /*autoReconnect=*/false, GstReceiverTest::kShortWatchdogTimeout);
    stream.window.show();
    stream.receiver->setVideoOutput(stream.output);
    QVERIFY(stream.startStreaming());
    if (leaking) {
        QVERIFY(GstVideoReceiverTestBase::runOnPipeline(stream.receiver.get(), [](GstElement* pipeline) {
            const GStreamer::GstElementPtr queue = branchHead(pipeline, GStreamer::PipelineBranch::Decoding, "queue");
            const GStreamer::GstPadPtr sink = GStreamer::adoptPad(gst_element_get_static_pad(queue.get(), "sink"));
            (void) gst_pad_add_probe(sink.get(), GST_PAD_PROBE_TYPE_BUFFER, leakingQueueProbe, new int(0), [](gpointer data) { delete static_cast<int*>(data); });
        }));
    }
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::longMs());
    verifyExpectedLogMessage();
    // Statistics that name the decoder which decodes were measured after the last replacement.
    QVERIFY_TRUE_WAIT(stream.receiver->stats().decoder == QLatin1String("avdec_h264"), TestTimeout::mediumMs());
    QCOMPARE(stream.receiver->stats().decoderRestarts, qint64(1));
    QVERIFY(stream.errorSpy.isEmpty());
}

void GstVideoReceiverPipelineTest::_testFailedDecoderLeavesAutoplugOnlyForAnother_data()
{
    QTest::addColumn<QString>("caps");
    QTest::addColumn<QByteArray>("userRanks");
    QTest::addColumn<bool>("demoted");

    const QString h264 = QStringLiteral("video/x-h264, stream-format=(string)byte-stream, alignment=(string)au");
    QTest::newRow("another decoder takes the stream") << h264 << QByteArray() << true;
    // Only the stub's template is wide enough for it. Without its decoder the stream would not decode at all.
    QTest::newRow("no other decoder takes the stream") << QStringLiteral("video/x-h264, stream-format=(string)qgc-test") << QByteArray() << false;
    QTest::newRow("ranked by the user") << h264 << QByteArray(kStubDecoderName) + ":MAX" << false;
}

void GstVideoReceiverPipelineTest::_testFailedDecoderLeavesAutoplugOnlyForAnother()
{
    QFETCH(QString, caps);
    QFETCH(QByteArray, userRanks);
    QFETCH(bool, demoted);

    GSTTEST_SKIP_UNLESS_FACTORIES("avdec_h264");
    const StubDecoderRegistration stubDecoder;
    QVERIFY(stubDecoder.registered());
    const TestFixtures::EnvVarFixture userRankEnv("GST_PLUGIN_FEATURE_RANK");
    qputenv("GST_PLUGIN_FEATURE_RANK", userRanks);

    const GStreamer::GstCapsPtr streamCaps = GStreamer::adoptCaps(gst_caps_from_string(caps.toLatin1().constData()));
    QVERIFY(streamCaps);
    QCOMPARE(GStreamer::demoteFailedDecoder(kStubDecoderName, streamCaps.get()), demoted);

    const GStreamer::GstFeaturePtr stub = GStreamer::adoptFeature(gst_registry_lookup_feature(gst_registry_get(), kStubDecoderName));
    QVERIFY(stub);
    QCOMPARE(gst_plugin_feature_get_rank(stub.get()), guint(demoted ? GST_RANK_NONE : GST_RANK_PRIMARY + 100));
}

void GstVideoReceiverPipelineTest::_testDecoderWaitsForTheMainWindowsSceneGraph()
{
#if defined(QGC_HAS_ANY_GPU_PATH)
    // Not exposed, so its scene graph isn't up.
    QQuickWindow mainWindow;
    QGCRhiCapture::connectQRhiWindowForTest(&mainWindow);
    QVERIFY(!HwBuffers::graphicsDeviceSettled());

    Receiver stream;
    QVERIFY(stream.startStreaming());
    stream.window.show();
    stream.receiver->setVideoOutput(stream.output);
    // Received, but not decoded, while the device Qt will render with is unknown.
    QVERIFY(stream.framesSent(GstReceiverTest::kFrameRate / 2));
    QVERIFY(stream.receiver->decoderName().isEmpty());
    QVERIFY(!stream.receiver->decoding());

    // The scene graph comes up, and the receivers ask again, as the backend has them do then.
    emit mainWindow.sceneGraphInitialized();
    GstVideoReceiver::onGraphicsDeviceSettled();
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::mediumMs());
#else
    QSKIP("Without a GPU path nothing waits for the main window's scene graph");
#endif
}

void GstVideoReceiverPipelineTest::_testLostGraphicsDeviceRestartsTheStream()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    // Held, so that what replaces them can't get their addresses.
    const GStreamer::GstElementPtr pipeline = stream.pipeline();
    const GStreamer::GstElementPtr sink = GStreamer::adoptElement(GST_ELEMENT(gst_object_ref(displaySink(stream.receiver.get()))));

    // What HwBuffers::onGraphicsDeviceRemoved() posts on a pipeline that was given the device: its GPU elements and
    // its video sink hold a device that is gone.
    QVERIFY(runOnPipeline(stream.receiver.get(), [](GstElement* running) {
        (void) gst_element_post_message(running, gst_message_new_element(GST_OBJECT(running), gst_structure_new_empty(HwBuffers::kGraphicsDeviceLostMessage)));
    }));

    // Not a failure: the stream is back at once, on a new pipeline and a new video sink.
    QVERIFY(stream.resumeSending());
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::mediumMs());
    QVERIFY(stream.pipeline().get() != pipeline.get());
    QVERIFY(displaySink(stream.receiver.get()) != sink.get());
    QVERIFY(stream.errorSpy.isEmpty());
}

#if defined(QGC_HAS_ANY_GPU_PATH)
void GstVideoReceiverPipelineTest::_testDecoderFailingOnALostGraphicsDeviceKeepsItsRank()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("avdec_h264");
    const GstTest::DecoderRankSnapshot decoderRanks;
    GStreamer::setCodecPriorities(VideoDecoderOption::Software);
    const StubDecoderRegistration failingDecoder(GstTest::StubDecoderFailure::AtFirstFrame);
    QVERIFY(failingDecoder.registered());

    static LostDeviceBridge lostDeviceBridge;
    static const HwPathDescriptor kLostDevicePath = {
        .path = HwVideoBufferPath::GlMemory,
        .matches = [](GstMemory*) { return false; },
        .bridge = []() -> GstContextBridgeBase& { return lostDeviceBridge; },
    };
    const GstHwPathRegistry::ScopedPathsForTest paths({&kLostDevicePath});
    QVERIFY(HwBuffers::graphicsDeviceLost());

    ignoreLogMessage("Video.GStreamer.GStreamerAPI", QtWarningMsg, QRegularExpression(QStringLiteral("Simulated hardware decoder failure")));
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Decoder error from .*Simulated hardware decoder failure")));
    // No decoder works on a device that is gone, so none is taken out of autoplug for failing on it: the decoder the
    // stream began with is given up, where the next one would otherwise have taken over.
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream without a picture:.*Simulated hardware decoder failure")));

    Receiver stream;
    stream.window.show();
    stream.receiver->setVideoOutput(stream.output);
    QVERIFY(stream.startStreaming());
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(stream.receiver->state(), State::Streaming);

    const GStreamer::GstFeaturePtr stub = GStreamer::adoptFeature(gst_registry_lookup_feature(gst_registry_get(), kStubDecoderName));
    QVERIFY(stub);
    QCOMPARE(gst_plugin_feature_get_rank(stub.get()), guint(GST_RANK_PRIMARY + 100));
}
#endif

void GstVideoReceiverPipelineTest::_testOverrunWithoutLeakLeavesKeyframeGateOpen()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    const auto scenario = std::make_shared<DisplayQueueScenario>();
    scenario->upstreamLoss = true;
    QVERIFY(stageDisplayQueue(stream.receiver.get(), scenario));
    QSignalSpy frameSpy(stream.videoSink(), &QVideoSink::videoFrameChanged);

    // The queue was full for a moment, but the decoder took a frame before the queue looked again, so nothing leaked
    // and the next buffer carries no DISCONT. A gate that closed for the overrun alone, or that took it for the leak
    // behind the DISCONT upstream sets on a later buffer, would keep its two seconds of this stream from the decoder,
    // as no keyframe opens it sooner.
    scenario->armed.store(true);
    QVERIFY_TRUE_WAIT(scenario->played.load(), TestTimeout::mediumMs());
    frameSpy.clear();
    QVERIFY_SIGNAL_COUNT_WAIT(frameSpy, GstReceiverTest::kFrameRate, TestTimeout::mediumMs());
    QCOMPARE_LT(scenario->longestGap.load(), GstClockTime{GST_SECOND});
}

void GstVideoReceiverPipelineTest::_testKeyframeGateOpensWithoutKeyframe()
{
    constexpr std::chrono::milliseconds kInstant{1};
    constexpr std::chrono::milliseconds kStatsInterval = GstReceiverTimings{}.watchdogInterval;

    // A stream timeout the gate's two seconds stay within.
    ManualReceiver stream(udpListenUri(), /*autoReconnect=*/false, GstReceiverTest::kWatchdogTimeout);
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    // Before the clock moves: a gate that a slow host's own leak closed would use up the warning, which comes only once.
    const auto scenario = std::make_shared<DisplayQueueScenario>();
    scenario->leak = true;
    QVERIFY(stageDisplayQueue(stream.receiver.get(), scenario));
    QVERIFY(stream.advance(2 * kStatsInterval));
    QVERIFY(stream.receiver->stats().valid);
    const qint64 droppedBefore = stream.receiver->stats().framesDropped;
    // The gate closes for the leaked frame and asks for a keyframe, which this stream never sends: UDP carries no
    // request to the sender, and every frame from here on is a delta frame.
    scenario->armed.store(true);
    QVERIFY_TRUE_WAIT(scenario->played.load(), TestTimeout::mediumMs());
    QVERIFY(stream.framesSent(kRecordFrames));
    const int gated = scenario->gated.load();
    QVERIFY(stream.advance(kMaxKeyframeWait - kInstant));
    QVERIFY(stream.framesSent(kRecordFrames));
    QCOMPARE(scenario->gated.load(), gated);
    QCOMPARE_GT(stream.receiver->stats().framesDropped, droppedBefore);

    // Rather than hold the picture for good, the gate opens again after its two seconds, and says why.
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^No keyframe within \\d+ ms of the request")));
    QSignalSpy frameSpy(stream.videoSink(), &QVideoSink::videoFrameChanged);
    QVERIFY(stream.advance(kInstant));
    QVERIFY_SIGNAL_COUNT_WAIT(frameSpy, GstReceiverTest::kFrameRate, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
}

void GstVideoReceiverPipelineTest::_testDecoderInsertionFailureKeepsStream_data()
{
    QTest::addColumn<bool>("sinkTaken");
    QTest::addColumn<QString>("warning");

    QTest::newRow("video sink held by another bin") << true << QStringLiteral("^Failed to add the video sink");
    QTest::newRow("display valve already linked") << false << QStringLiteral("^Unable to insert the decoder");
}

void GstVideoReceiverPipelineTest::_testDecoderInsertionFailureKeepsStream()
{
    QFETCH(bool, sinkTaken);
    QFETCH(QString, warning);

    // Before the receiver, which they outlive: what keeps its decoder out of the pipeline.
    const GStreamer::GstElementPtr otherBin = GStreamer::adoptFloating(gst_bin_new(nullptr));
    const GStreamer::GstPadPtr otherPad = GStreamer::adoptFloating(gst_pad_new("other", GST_PAD_SINK));

    ManualReceiver stream;
    stream.window.show();
    stream.receiver->setVideoOutput(stream.output);
    if (sinkTaken) {
        QVERIFY(gst_bin_add(GST_BIN(otherBin.get()), displaySink(stream.receiver.get())));
    }
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Connecting));
    if (!sinkTaken) {
        bool linked = false;
        QVERIFY(runOnPipeline(stream.receiver.get(), [&linked, &otherPad](GstElement* pipeline) {
            // The source pad of the display branch's valve is where the decoder goes.
            const GStreamer::GstElementPtr valve = branchHead(pipeline, GStreamer::PipelineBranch::Decoding, "valve");
            const GStreamer::GstPadPtr src = GStreamer::adoptPad(valve ? gst_element_get_static_pad(valve.get(), "src") : nullptr);
            linked = src && (gst_pad_link(src.get(), otherPad.get()) == GST_PAD_LINK_OK);
        }));
        QVERIFY(linked);
    }
    const QRegularExpression insertionWarning(warning);
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, insertionWarning);
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream without a picture:")));

    // A stream that can't be shown is still received, as one whose decoder keeps failing: only its picture is
    // missing, which the user is told once.
    QVERIFY(stream.sender.start(stream.udpPort()));
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(stream.waitForState(State::Streaming));
    QVERIFY(!stream.receiver->decoding());

    // The decoder is tried again, and gets in once nothing is in its way.
    if (sinkTaken) {
        QVERIFY(gst_bin_remove(GST_BIN(otherBin.get()), displaySink(stream.receiver.get())));
    } else {
        QVERIFY(runOnPipeline(stream.receiver.get(), [&otherPad](GstElement* /*pipeline*/) {
            const GStreamer::GstPadPtr src = GStreamer::adoptPad(gst_pad_get_peer(otherPad.get()));
            (void) gst_pad_unlink(src.get(), otherPad.get());
        }));
    }
    QVERIFY(stream.advance(GstReceiverTest::kFirstReconnectDelay));
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::mediumMs());
    QCOMPARE(stream.receiver->state(), State::Streaming);
    QCOMPARE(stream.errorSpy.count(), 1);
}

void GstVideoReceiverPipelineTest::_testScreenshotSavesDisplayedFrame()
{
    Receiver stream;
    const QString path = tempFilePath(QStringLiteral("screenshot.png"));

    expectLogMessage("Video.VideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^No video output to take a screenshot from")));
    QVERIFY(!stream.receiver->takeScreenshot(path));
    verifyExpectedLogMessage();

    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    QVERIFY_TRUE_WAIT(stream.videoSink()->videoFrame().isValid(), TestTimeout::mediumMs());

    // Qt Multimedia converts on the CPU when the platform (offscreen here) has no RHI, and says so.
    QVERIFY(stream.receiver->takeScreenshot(path));
    // Written off the GUI thread.
    QTRY_COMPARE_WITH_TIMEOUT(QImage(path).size(), QSize(kFrameWidth, kFrameHeight), TestTimeout::mediumMs());
}

void GstVideoReceiverPipelineTest::_testDeactivateReleasesDisplayedFrame()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    QVERIFY_TRUE_WAIT(stream.videoSink()->videoFrame().isValid(), TestTimeout::mediumMs());

    stream.receiver->setActive(false);
    QVERIFY_TRUE_WAIT(!stream.videoSink()->videoFrame().isValid(), TestTimeout::mediumMs());

    // Releasing the frame keeps the output bound: the next stream shows again.
    QVERIFY(stream.startStreaming());
    QVERIFY_TRUE_WAIT(stream.videoSink()->videoFrame().isValid(), TestTimeout::mediumMs());
}

void GstVideoReceiverPipelineTest::_testResolutionChangeUpdatesVideoSize()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    QVERIFY_TRUE_WAIT(stream.receiver->videoSize() == QSize(kFrameWidth, kFrameHeight), TestTimeout::mediumMs());
    const qsizetype stateChanges = stream.stateSpy.count();
    const qsizetype sizeChanges = stream.sizeSpy.count();

    // A camera switching resolution mid-stream: its next keyframe carries the new parameter sets.
    QVERIFY2(stream.sender.switchTo(QString::fromLatin1(GstTest::kH264SmallStream)), qPrintable(stream.sender.error()));
    QVERIFY_TRUE_WAIT(stream.receiver->videoSize() == QSize(160, 120), TestTimeout::mediumMs());
    QVERIFY(stream.sizeSpy.count() > sizeChanges);

    // Taken in stride: no reconnect, no error.
    QCOMPARE(stream.stateSpy.count(), stateChanges);
    QCOMPARE(stream.receiver->state(), State::Streaming);
    QVERIFY(stream.errorSpy.isEmpty());
}

void GstVideoReceiverPipelineTest::_testMissingDecoderIsNamed()
{
    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    stream.stateSpy.clear();
    stream.decodingSpy.clear();

    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Missing GStreamer plugin: .*H\\.265")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Decoder error from ")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream without a picture:")));
    // What decodebin3 posts for a stream no installed decoder takes: which one is missing, then that one is.
    QVERIFY(runOnPipeline(stream.receiver.get(), [](GstElement* pipeline) {
        const GStreamer::GstElementPtr decoder = GstTest::findByFactory(pipeline, "decodebin3");
        const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(gst_caps_new_empty_simple("video/x-h265"));
        (void) gst_element_post_message(decoder.get(), gst_missing_decoder_message_new(decoder.get(), caps.get()));
        GError* const error = g_error_new_literal(GST_CORE_ERROR, GST_CORE_ERROR_MISSING_PLUGIN, "Your GStreamer installation is missing a plug-in.");
        (void) gst_element_post_message(decoder.get(), gst_message_new_error(GST_OBJECT(decoder.get()), error, nullptr));
        g_error_free(error);
    }));

    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    const QString message = stream.errorSpy.constFirst().constFirst().toString();
    QVERIFY2(message.contains(QLatin1String("H.265")), qPrintable(message));
    // The picture is gone, not the stream, which a recording still gets.
    QVERIFY(!stream.decodingSpy.isEmpty());
    QCOMPARE(stream.decodingSpy.constFirst().constFirst().toBool(), false);

    // A new video output gets a decoder at once, which this stream does have.
    stream.receiver->setVideoOutput(nullptr);
    QVERIFY(stream.display());
    QVERIFY2(stream.stateSpy.isEmpty(), "A stream that only couldn't be decoded was set up anew");
    QCOMPARE(stream.errorSpy.count(), 1);
}

void GstVideoReceiverPipelineTest::_testSilentFlowErrorStaysInItsBranch_data()
{
    QTest::addColumn<bool>("recorder");

    QTest::newRow("decoder") << false;
    QTest::newRow("recorder") << true;
}

void GstVideoReceiverPipelineTest::_testSilentFlowErrorStaysInItsBranch()
{
    QFETCH(bool, recorder);

    Receiver stream;
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());
    if (recorder) {
        QVERIFY(stream.record(tempFilePath(QStringLiteral("flow-error.mp4"))));
    }
    const GStreamer::GstElementPtr pipeline = stream.pipeline();
    const qsizetype decodingChanges = stream.decodingSpy.count();
    stream.stateSpy.clear();

    expectLogMessage(
        "Video.GStreamer.GstVideoReceiver", QtWarningMsg,
        QRegularExpression(recorder ? QStringLiteral("^Recording error: .*Internal data stream error") : QStringLiteral("^Decoder error from .*Internal data stream error")));
    bool refusing = false;
    QVERIFY(runOnPipeline(stream.receiver.get(), [&refusing, recorder](GstElement* streamPipeline) {
        // Behind the sink pad the branch's valve pushes into: the first pad inside the part the branch can replace.
        const GStreamer::GstElementPtr part =
            recorder ? GStreamer::adoptElement(gst_bin_get_by_name(GST_BIN(streamPipeline), "sinkbin")) : GstTest::findByFactory(streamPipeline, "decodebin3");
        const GStreamer::GstPadPtr entrance = GStreamer::adoptPad(part ? gst_element_get_static_pad(part.get(), "sink") : nullptr);
        const GStreamer::GstPadPtr inside = GStreamer::adoptPad(entrance ? gst_ghost_pad_get_target(GST_GHOST_PAD(entrance.get())) : nullptr);
        refusing = inside && (gst_pad_add_probe(inside.get(), GST_PAD_PROBE_TYPE_BUFFER, refuseBufferSilently, nullptr, nullptr) != 0);
    }));
    QVERIFY(refusing);

    if (recorder) {
        QVERIFY_SIGNAL_COUNT_WAIT(stream.recordingFinishedSpy, 1, TestTimeout::mediumMs());
        QVERIFY(!Receiver::lastFinished(stream.recordingFinishedSpy, 1).isEmpty());
    } else {
        // A new decoder takes over.
        QVERIFY_SIGNAL_COUNT_WAIT(stream.decodingSpy, decodingChanges + 2, TestTimeout::mediumMs());
        QVERIFY(stream.receiver->decoding());
    }
    verifyExpectedLogMessage();

    // The tee never saw the failure: the stream runs on in the same pipeline.
    QVERIFY(stream.framesSent(kRecordFrames));
    QCOMPARE(stream.pipeline().get(), pipeline.get());
    QVERIFY2(stream.stateSpy.isEmpty(), "A branch's flow error restarted the stream");
    QVERIFY(stream.errorSpy.isEmpty());
}

UT_REGISTER_TEST(GstVideoReceiverPipelineTest)
