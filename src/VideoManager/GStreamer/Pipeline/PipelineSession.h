#pragma once

#include <atomic>
#include <memory>
#include <optional>

#include <QtCore/QObject>
#include <QtCore/QString>

#include "AudioBranch.h"
#include "DecodingBranch.h"
#include "GstBusPump.h"
#include "GstScoped.h"
#include "PipelineStatsProbe.h"
#include "RecordingBranch.h"
#include "VideoStreamStatsMeter.h"

class PipelineDotDumper;
class RuntimeScheduler;
class StreamWatchdog;
struct VideoStreamStats;

namespace GstQgc {

struct PathStats;
struct SinkBin;

}  // namespace GstQgc

/// \brief One receiver pipeline: source ! tee, with the display and recording branches behind the tee, and for an RTSP
/// stream whose audio is wanted (Settings::audio) the AudioBranch behind the source's audio pad.
///
/// Lives on the receiver's worker thread and owns everything about its pipeline: the elements, the bus, the probes
/// and the branches. Streaming threads hand their work to the session as queued calls, so once shutdown() has stopped
/// the pipeline and detached the bus, deleting the session drops whatever they left behind.
///
/// Bus handling, through a GstBusPump: a sync handler does only what can't wait, closing the valve in front of a
/// failing branch; everything else is popped on the worker, where the bus's poll fd wakes it up.
///
/// The session recovers its branches from their errors itself: a failing decoder is replaced, or given up for a while
/// when it keeps failing or misses a plugin, and a failing recorder ends the recording. A stalled decoder is the
/// listener's to notice, and to replace through restartDecoder(). Failures of the stream as a whole go to the
/// Listener, which decides whether to reconnect: a stream that only can't be decoded hasn't failed.
class PipelineSession : public QObject
{
    Q_OBJECT

public:
    struct Settings
    {
        QString uri;
        QString redactedUri;
        bool lowLatency = false;
        int rtpJitterLatencyMs = 0;
        /// Plays the RTSP stream's audio through an AudioBranch.
        bool audio = false;
        int softwareDecoderThreads = 1;
        StreamCertificateTrust::Policy certificatePolicy{};
        GstReceiverTimings timings{};
    };

    struct Failure
    {
        QString reason;          ///< For the log.
        QString message;         ///< For the user.
        bool permanent = false;  ///< Retrying can't help: unsupported URI, missing plugin, refused credentials or certificate.
    };

    /// Called on the worker. Only onSessionFailed(), which comes from the event loop, may end the session; the others
    /// can come from inside a call into it.
    class Listener : public DecodingBranch::Listener, public RecordingBranch::Listener
    {
    public:
        /// The first frame reached the tee.
        virtual void onSessionStreaming() = 0;
        /// The stream failed; the session ignores further failures until it is shut down.
        virtual void onSessionFailed(const Failure& failure) = 0;
        /// The graphics device the pipeline was given is gone (HwBuffers::kGraphicsDeviceLostMessage). The stream
        /// didn't fail, but its pipeline and video sink hold what is left of the device and must go.
        virtual void onSessionGraphicsDeviceLost() = 0;

    protected:
        ~Listener() = default;
    };

    PipelineSession(const Settings& settings, Listener& listener, StreamWatchdog& watchdog, RuntimeScheduler& scheduler, const PipelineDotDumper& dotDumper,
                    QObject* parent = nullptr);
    ~PipelineSession() override;

    /// Builds the pipeline and sets it PLAYING. Returns why when it can't; shut the session down then.
    [[nodiscard]] std::optional<Failure> start();

    void setVideoSink(const GstQgc::SinkBin* sink);
    void setRecording(const std::optional<RecordingBranch::Request>& request);
    /// DecodingBranch::restartDecoder().
    void restartDecoder(const char* reason, const QString& cause);

    /// Of a streaming session: SourceFactory::acceptedCertificate().
    QString acceptedCertificate() const;

    bool displaying() const;
    GstQgc::PathStats sinkPathStats() const;

    /// Measures the stream for VideoStreamStats: its cumulative counters into @p counters, for VideoStreamStatsMeter,
    /// and what it is now into @p stats (latency, RTP jitter, codec, decoder and display path). Not const: the display
    /// path is the one most frames took since the previous call.
    void sampleStats(VideoStreamStatsMeter::Counters& counters, VideoStreamStats& stats);

    GstElement* pipeline() const { return _pipeline.get(); }

    /// Writes PipelineDotDumper::snapshot() of the pipeline under @p tag.
    void snapshot(const QString& tag) const;

    /// Drains an open recording into its file (at most RecordingBranch::kFinalizeTimeout), stops the pipeline and
    /// detaches the bus: nothing the pipeline does reaches the session afterwards. Reports the end of decoding and of
    /// the recording to the listener. Idempotent; the destructor calls it too.
    void shutdown();

private:
    void _post(std::function<void()> task);
    void _fail(const Failure& failure);

    /// Posting threads: what can't wait for the worker.
    GstBusSyncReply _onBusSync(GstMessage* message);
    void _handleMessage(GstMessage* message);
    void _onBusError(GstMessage* message);
    QString _takeStartError();
    /// Keeps what a missing-plugin message names, for the MISSING_PLUGIN error its branch posts next.
    void _noteMissingPlugin(GstMessage* message);

    void _linkSourcePad(GstPad* pad);
    void _linkAudioPad(GstPad* pad);
    void _onFirstFrame();
    void _logLatency();

    static void _onSourcePadAdded(GstElement* source, GstPad* pad, gpointer data);
    static GstPadProbeReturn _teeProbe(GstPad* pad, GstPadProbeInfo* info, gpointer data);
    static GstPadProbeReturn _sourceEosProbe(GstPad* pad, GstPadProbeInfo* info, gpointer data);

    const Settings _settings;
    Listener& _listener;
    StreamWatchdog& _watchdog;
    RuntimeScheduler& _scheduler;
    const PipelineDotDumper& _dotDumper;

    GStreamer::GstElementPtr _pipeline;
    // Owned by the pipeline.
    GstElement* _tee = nullptr;
    GstElement* _source = nullptr;
    // Fixed once the pipeline runs, so the sync handler may read them.
    GstElement* _displayValve = nullptr;
    GstElement* _recordingValve = nullptr;

    GstBusPump _bus;

    std::unique_ptr<DecodingBranch> _decoding;
    std::unique_ptr<RecordingBranch> _recording;
    /// Only with Settings::audio.
    std::unique_ptr<AudioBranch> _audio;
    GStreamer::PadProbe _teeFrameProbe;
    GStreamer::PadProbe _sourceEos;
    GStreamer::ScopedSignal _sourcePadAdded;

    enum class Phase : uint8_t
    {
        Running,
        Failed,       ///< Reported to the listener; later failures are ignored.
        TearingDown,  ///< In shutdown(): finalizing a recording, then stopping.
        Down,         ///< Stopped: work streaming threads queued is stale.
    };

    bool _tearingDown() const { return _phase >= Phase::TearingDown; }

    Phase _phase = Phase::Running;
    bool _streaming = false;
    /// The plugin last reported missing, as GStreamer describes it ("H.265 decoder"), and where.
    QString _missingPlugin;
    GStreamer::PipelineBranch _missingPluginBranch = GStreamer::PipelineBranch::None;
    PipelineStatsProbe _statsProbe;
};
