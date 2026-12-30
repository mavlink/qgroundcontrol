#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

#include <gst/gst.h>

#include <QtCore/QString>
#include <QtMultimediaQuick/private/qquickvideooutput_p.h>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>

#include "BranchContext.h"
#include "GStreamerHelpers.h"
#include "GStreamerTestBase.h"
#include "GStreamerTestHelpers.h"
#include "GstReceiverTimings.h"
#include "GstScoped.h"
#include "GstVideoReceiver.h"
#include "ManualScheduler.h"
#include "RecordingBranch.h"
#include "VideoReceiver.h"
#include "VideoTestHelpers.h"

namespace GstReceiverTest {

struct Gate;

}

/// Base of the tests that drive GstVideoReceiver end to end against in-process H.264 and H.265 streams on loopback.
class GstVideoReceiverTestBase : public GStreamerTestBase
{
    Q_OBJECT

public:
    /// Runs @p task with @p receiver's pipeline (null when none runs) on the worker thread that owns it, and waits for
    /// it, for at most ten seconds: false when the worker didn't get to it.
    static bool runOnPipeline(GstVideoReceiver* receiver, const std::function<void(GstElement* pipeline)>& task);
    static GstElement* displaySink(const GstVideoReceiver* receiver);
    /// The qgcqvideosink of @p receiver's display sink; null while it has none.
    static GStreamer::GstElementPtr displayVideoSink(const GstVideoReceiver* receiver);
    /// Posts @p receiver's worker a task that keeps it busy until @p gate opens.
    static void holdWorker(GstVideoReceiver* receiver, const std::shared_ptr<GstReceiverTest::Gate>& gate);
    /// Has @p receiver's worker move @p clock, its own, on by @p duration, and waits until what it reported meanwhile
    /// has arrived.
    static bool advanceWorker(GstVideoReceiver* receiver, ManualScheduler& clock, std::chrono::milliseconds duration);

protected slots:
    void initTestCase() override;
};

namespace GstReceiverTest {

using State = VideoReceiver::State;
using FileFormat = VideoReceiver::FileFormat;

// The stream GstTest::FixtureRtpSender sends: 320x240 at 30 fps, a keyframe every 5 frames.
inline constexpr int kFrameRate = GstTest::kStreamFrameRate;
inline constexpr int kFrameWidth = 320;
inline constexpr int kFrameHeight = 240;
// Frames the sender produces while a recording is open. Some may still be in flight when the
// recording ends, but a finalized file holds far more than kMinRecordedFrames; a file cut off
// before its final moov holds only the samples of the first header update (one).
inline constexpr int kRecordFrames = 15;
inline constexpr int kMinRecordedFrames = 5;
inline constexpr std::chrono::milliseconds kWatchdogInterval{100};
inline constexpr std::chrono::seconds kWatchdogTimeout{5};
// The shortest watchdog timeout, so losing the stream is noticed within about two seconds.
inline constexpr std::chrono::seconds kShortWatchdogTimeout{1};
// The first reconnect follows a failure after 1 s.
inline constexpr std::chrono::milliseconds kFirstReconnectDelay{1000};
// A recording that waits this long to close was closed by the finalize timeout, not by its recorder's EOS.
inline constexpr qint64 kFinalizeTimeoutMs = std::chrono::milliseconds(RecordingBranch::kFinalizeTimeout).count();

inline QString loopbackUri(QLatin1StringView scheme, quint16 port)
{
    return QStringLiteral("%1://127.0.0.1:%2").arg(scheme).arg(port);
}

inline QString udpListenUri()
{
    return loopbackUri(QLatin1StringView("udp"), 0);
}

/// The head (@p factoryName: "queue" or "valve") of @p pipeline's tee branch @p branch, or null.
inline GStreamer::GstElementPtr branchHead(GstElement* pipeline, GStreamer::PipelineBranch branch, const char* factoryName)
{
    if (!pipeline) {
        return nullptr;
    }
    for (GStreamer::GstElementPtr& element : GstTest::childElements(GST_BIN(pipeline))) {
        if ((g_strcmp0(GStreamer::factoryNameOf(GST_OBJECT(element.get())), factoryName) == 0) && (GStreamer::branchOf(GST_OBJECT(element.get())) == branch)) {
            return std::move(element);
        }
    }
    return nullptr;
}

/// Holds a streaming thread inside a pad probe until released; shared with the probe, which may outlive the test.
struct Gate
{
    void wait()
    {
        std::unique_lock lock(mutex);
        reached = true;
        changed.notify_all();
        changed.wait(lock, [this] { return open; });
    }

    /// Blocks until a thread waits at the gate, or did; false when none does within @p timeout.
    [[nodiscard]] bool waitUntilReached(std::chrono::milliseconds timeout)
    {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, timeout, [this] { return reached; });
    }

    void release()
    {
        {
            const std::lock_guard lock(mutex);
            open = true;
        }
        changed.notify_all();
    }

    std::mutex mutex;
    std::condition_variable changed;
    bool open = false;
    bool reached = false;
};

/// Holds the streaming thread that pushes into @p element's sink pad until @p gate opens.
inline bool holdAtSink(GstElement* element, const std::shared_ptr<Gate>& gate)
{
    const GStreamer::GstPadPtr pad = GStreamer::adoptPad(element ? gst_element_get_static_pad(element, "sink") : nullptr);
    return pad &&
        gst_pad_add_probe(
               pad.get(), GST_PAD_PROBE_TYPE_BUFFER,
               [](GstPad*, GstPadProbeInfo*, gpointer data) {
                   (*static_cast<std::shared_ptr<Gate>*>(data))->wait();
                   return GST_PAD_PROBE_OK;
               },
               new std::shared_ptr<Gate>(gate), [](gpointer data) { delete static_cast<std::shared_ptr<Gate>*>(data); });
}

/// A GstVideoReceiver receiving @p uri, with spies on its signals, a VideoOutput in a shown window, and a sender of the
/// test stream @p stream for its UDP port. Its worker looks at the stream more often than the app's, so that tests wait less.
struct Receiver : VideoTestHelpers::SpiedReceiver<GstVideoReceiver>
{
    explicit Receiver(const QString& uri = udpListenUri(), bool autoReconnect = false, std::chrono::seconds timeout = kWatchdogTimeout,
                      const QString& stream = QString::fromLatin1(GstTest::kH264Stream))
        : Receiver(GstReceiverTimings{.watchdogInterval = kWatchdogInterval}, uri, autoReconnect, timeout, stream)
    {}

    /// With @p timings in place of the app's, for a test that would have to wait one of them out.
    explicit Receiver(const GstReceiverTimings& timings, const QString& uri = udpListenUri(), bool autoReconnect = false, std::chrono::seconds timeout = kWatchdogTimeout,
                      const QString& stream = QString::fromLatin1(GstTest::kH264Stream))
        : Receiver(std::make_unique<GstVideoReceiver>(nullptr, timings), uri, autoReconnect, timeout, stream)
    {}

    explicit Receiver(std::unique_ptr<GstVideoReceiver> tested, const QString& uri = udpListenUri(), bool autoReconnect = false, std::chrono::seconds timeout = kWatchdogTimeout,
                      const QString& stream = QString::fromLatin1(GstTest::kH264Stream))
        : SpiedReceiver(std::move(tested))
        , output(new QQuickVideoOutput(window.contentItem()))
        , decodingSpy(receiver.get(), &VideoReceiver::decodingChanged)
        , recordingSpy(receiver.get(), &VideoReceiver::recordingChanged)
        , sizeSpy(receiver.get(), &VideoReceiver::videoSizeChanged)
        , sender(stream)
    {
        window.resize(kFrameWidth, kFrameHeight);
        output->setSize(QSizeF(kFrameWidth, kFrameHeight));
        receiver->setConfig({.uri = uri, .timeout = timeout, .autoReconnect = autoReconnect});
        // The CPU display path needs no GPU on the test host.
        receiver->setDisplayConfig({.conversionElement = {}, .disablePixelAspectRatio = false, .gpuZeroCopy = false});
    }

    ~Receiver() { receiver.reset(); }

    /// The UDP port the receiver's source listens on, 0 without one.
    quint16 udpPort() const
    {
        gint port = 0;
        (void) GstVideoReceiverTestBase::runOnPipeline(receiver.get(), [&port](GstElement* pipeline) {
            if (const GStreamer::GstElementPtr source = GstTest::findByFactory(pipeline, "udpsrc")) {
                g_object_get(source.get(), "port", &port, nullptr);
            }
        });
        return static_cast<quint16>(port);
    }

    /// Activates the receiver and, once its pipeline listens, starts sending to it.
    [[nodiscard]] bool startStreaming()
    {
        receiver->setActive(true);
        return waitForState(State::Connecting) && sender.start(udpPort()) && waitForState(State::Streaming);
    }

    /// Sends to the port of the receiver's current pipeline, once it listens again.
    [[nodiscard]] bool resumeSending() { return waitForState(State::Connecting) && sender.start(udpPort()) && waitForState(State::Streaming); }

    /// Displays the stream in the visible window's VideoOutput.
    [[nodiscard]] bool display()
    {
        window.show();
        receiver->setVideoOutput(output);
        return UnitTest::waitForCondition([this] { return receiver->decoding(); }, TestTimeout::mediumDuration(), u"decoding");
    }

    QVideoSink* videoSink() const { return output->videoSink(); }

    /// A ref on the current pipeline, which keeps its address from being reused by the next one.
    GStreamer::GstElementPtr pipeline() const
    {
        GStreamer::GstElementPtr current;
        (void) GstVideoReceiverTestBase::runOnPipeline(
            receiver.get(), [&current](GstElement* pipeline) { current = GStreamer::adoptElement(pipeline ? GST_ELEMENT(gst_object_ref(pipeline)) : nullptr); });
        return current;
    }

    /// Waits for the recorder to accept the first keyframe of the new file.
    [[nodiscard]] bool openRecording(const QString& path, FileFormat format = FileFormat::Mp4)
    {
        const int started = recordingStartedSpy.count();
        receiver->startRecording(path, format);
        return UnitTest::waitForSignalCount(recordingStartedSpy, started + 1, TestTimeout::mediumDuration(), u"recordingStarted");
    }

    /// Sends enough frames after the file opens to check playback after finalization.
    [[nodiscard]] bool record(const QString& path, FileFormat format = FileFormat::Mp4) { return openRecording(path, format) && framesSent(kRecordFrames); }

    [[nodiscard]] bool framesSent(int count)
    {
        const int first = sender.frames();
        return UnitTest::waitForCondition([this, first, count] { return sender.frames() >= (first + count); }, TestTimeout::mediumDuration(), u"frames sent");
    }

    /// Adds @p probe to the pad @p padName of the head (@p factoryName: "queue" or "valve") of the tee branch
    /// @p branch, on the worker.
    [[nodiscard]] bool probeBranchHead(GStreamer::PadProbe& probe, GStreamer::PipelineBranch branch, const char* factoryName, const char* padName, GstPadProbeType type,
                                       GstPadProbeCallback callback, gpointer data) const
    {
        bool added = false;
        (void) GstVideoReceiverTestBase::runOnPipeline(receiver.get(), [&](GstElement* pipeline) {
            const GStreamer::GstElementPtr head = branchHead(pipeline, branch, factoryName);
            const GStreamer::GstPadPtr pad = GStreamer::adoptPad(head ? gst_element_get_static_pad(head.get(), padName) : nullptr);
            added = pad && probe.add(pad.get(), type, callback, data);
        });
        return added;
    }

    /// Holds the recorder's filesink until @p gate opens.
    [[nodiscard]] bool blockRecorder(const std::shared_ptr<Gate>& gate) const
    {
        bool blocked = false;
        (void) GstVideoReceiverTestBase::runOnPipeline(
            receiver.get(), [&blocked, gate](GstElement* pipeline) { blocked = holdAtSink(GstTest::findByFactory(pipeline, "filesink").get(), gate); });
        return blocked;
    }

    /// Holds the streaming thread that feeds the decoder until @p gate opens, as a decoder that doesn't return does.
    [[nodiscard]] bool blockDecoder(const std::shared_ptr<Gate>& gate) const
    {
        bool blocked = false;
        (void) GstVideoReceiverTestBase::runOnPipeline(
            receiver.get(), [&blocked, gate](GstElement* pipeline) { blocked = holdAtSink(GstTest::findByFactory(pipeline, "decodebin3").get(), gate); });
        return blocked && gate->waitUntilReached(TestTimeout::mediumDuration());
    }

    /// Posts an ERROR message from the pipeline's @p factoryName element, as the element would.
    [[nodiscard]] bool postError(const char* factoryName, GQuark domain, gint code, const char* text, const char* debug = nullptr) const
    {
        bool posted = false;
        (void) GstVideoReceiverTestBase::runOnPipeline(receiver.get(), [&](GstElement* pipeline) {
            if (const GStreamer::GstElementPtr element = GstTest::findByFactory(pipeline, factoryName)) {
                const GStreamer::GErrorPtr error = GStreamer::adoptError(g_error_new_literal(domain, code, text));
                posted = gst_element_post_message(element.get(), gst_message_new_error(GST_OBJECT(element.get()), error.get(), debug));
            }
        });
        return posted;
    }

    static QString lastFinished(const QSignalSpy& spy, int argument) { return spy.constLast().at(argument).toString(); }

    QQuickWindow window;
    QQuickVideoOutput* const output;
    QSignalSpy decodingSpy;
    QSignalSpy recordingSpy;
    QSignalSpy sizeSpy;
    GstTest::FixtureRtpSender sender;
};

struct WorkerClock
{
    /// The worker's, which deletes it.
    ManualScheduler* const clock = new ManualScheduler;
};

/// A Receiver whose worker's time stands still until the test moves it: its watchdog, statistics, keyframe gate, and
/// the waits before a reconnect and before another decoder. The stream itself runs in real time.
struct ManualReceiver : private WorkerClock, Receiver
{
    explicit ManualReceiver(const QString& uri = udpListenUri(), bool autoReconnect = false, std::chrono::seconds timeout = kShortWatchdogTimeout,
                            const GstReceiverTimings& timings = {})
        : Receiver(std::make_unique<GstVideoReceiver>(nullptr, timings, nullptr, clock), uri, autoReconnect, timeout)
    {}

    [[nodiscard]] bool advance(std::chrono::milliseconds duration) { return GstVideoReceiverTestBase::advanceWorker(receiver.get(), *clock, duration); }

    /// Moves the time on by the worker's looks at the stream until it is in @p state, for a minute at most: a frame
    /// that was still on its way starts the watchdog's wait over.
    [[nodiscard]] bool advanceToState(State state)
    {
        for (int look = 0; (look < 60) && (receiver->state() != state); ++look) {
            if (!advance(GstReceiverTimings{}.watchdogInterval)) {
                return false;
            }
        }
        return receiver->state() == state;
    }
};

}  // namespace GstReceiverTest
