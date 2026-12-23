#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <optional>
#include <thread>

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QtTypes>
#include <QtMultimedia/QVideoFrame>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QSslCertificate>

#include "DisplayOrientation.h"
#include "FFmpegDecodeQueue.h"
#include "FFmpegHardwareDecoderCheck.h"
#include "FFmpegPointers.h"
#include "FFmpegStreamRecorder.h"
#include "H264FrameOrderHint.h"
#include "KeyframeIntervalMeter.h"
#include "VideoStreamStatsMeter.h"
#include "VideoStreamUri.h"

struct AVCodecParameters;
struct AVStream;
class StreamWatchdog;

/// One connection of an FFmpegVideoReceiver to its stream, on two threads of its own. The session's thread opens the
/// stream with libavformat and reads its video packets, or puts them together itself from RTP over UDP
/// (RtpFrameAssembler); each goes to the receiver's recorder, which copies it while it
/// records this session, and while the receiver displays to the decoder's thread. That one decodes them with
/// libavcodec, a hardware decoder first, and hands over each frame as soon as it is decoded (a MediaCodec decoder's
/// when it is ready, see _awaitFrame()). Nothing waits for a clock, and packets queue only while the decoder is busy
/// (FFmpegDecodeQueue): FFmpeg's input buffering is off, the RTP reordering waits the config's jitter latency (in
/// low-latency mode kFFmpegLowLatencyReorderWait at most, and not at all for RTSP), and the decoder gives out each
/// frame as it can (slice threads; frame threads only when the config asks for more than one).
///
/// Threading: the receiver constructs, starts, steers (setDecoding(), requestStop()) and destroys it on its own thread.
/// The session's thread and the decoder's, which it starts and waits for, call the Listener. A stop request interrupts
/// a blocking open or read at once: FFmpeg asks the interrupt callback at least every 100 ms while it waits on the
/// network. The destructor requests a stop and waits for the threads.
class FFmpegStreamSession
{
public:
    struct Settings
    {
        VideoStreamUri::FFmpegSource source;
        /// The stream's URI without credentials, for logs.
        QString redactedUri;
        /// How long FFmpeg waits on a server that doesn't answer (RTSP, TCP). A UDP port waits for its sender.
        std::chrono::milliseconds networkTimeout{3000};
        bool lowLatency = false;
        int rtpJitterLatencyMs = 80;
        int softwareDecoderThreads = 1;
        /// A hardware decoder is tried first: VA-API, then NVDEC; MediaCodec on Android.
        bool hardwareDecoding = true;
        /// Frames are presented at their pixel aspect ratio.
        bool squarePixels = true;
        /// Set for an rtsps:// server whose self-signed certificate was accepted: the only one trusted then, under any
        /// name, and the address of the server that presented it.
        QSslCertificate trustedCertificate;
        QHostAddress trustedAddress;
    };

    struct Failure
    {
        QString message;
        /// Another session can't fare better: FFmpeg has no protocol or demuxer for the URL.
        bool permanent = false;
    };

    struct DecoderInfo
    {
        /// The libavcodec decoder, with the hardware it decodes on unless it is that hardware's own decoder:
        /// "h264 (VA-API)", "h264_mediacodec".
        QString name;
        bool hardware = false;
    };

    /// Totals since the session started.
    struct Counters
    {
        quint64 packets = 0;
        quint64 bytes = 0;
        quint64 framesDecoded = 0;
        /// FFmpegDecodeQueue::skipped(): a packet is a frame.
        quint64 framesSkipped = 0;
        /// The last frame decoded was in GPU memory.
        bool hardwareFrames = false;
        /// KeyframeIntervalMeter's, of the video packets' timestamps; -1 before the second keyframe.
        double keyframeIntervalMs = -1.0;
        /// Of a udp:// or udp265:// stream, whose packets RtpFrameAssembler counts.
        std::optional<VideoStreamStatsMeter::RtpCounters> rtp{};
        /// Theirs; -1 before the second packet, and for any other stream.
        double jitterMs = -1.0;
    };

    /// Called on the session's thread, and on the decoder's where noted.
    class Listener
    {
    public:
        virtual ~Listener() = default;
        /// The first video packet arrived, of a stream of @p codec: "H.264", "H.265", ...
        virtual void onSessionStreaming(quint64 session, const QString& codec) = 0;
        /// A decoder opened for the stream, the first or in place of one that failed. The decoder's thread.
        virtual void onSessionDecoder(quint64 session, const DecoderInfo& decoder) = 0;
        /// A frame was decoded, which started to arrive at @p arrival if that is known. The decoder's thread.
        virtual void onSessionFrame(quint64 session, QVideoFrame frame, std::optional<FFmpegDecodeQueue::TimePoint> arrival) = 0;
        /// The stream's video can't be decoded; the session goes on without a picture. Once per session. The decoder's
        /// thread.
        virtual void onSessionDecoderFailed(quint64 session, const QString& message) = 0;
        /// The last call, as the session's thread ends: after a stop request without a failure.
        virtual void onSessionEnded(quint64 session, const std::optional<Failure>& failure) = 0;
    };

    /// @p id names the session in the listener's calls and to @p recorder. Each video packet is a source frame of
    /// @p watchdog, noted on the session's thread.
    FFmpegStreamSession(quint64 id, const Settings& settings, Listener& listener, FFmpegStreamRecorder& recorder, StreamWatchdog& watchdog);
    ~FFmpegStreamSession();

    FFmpegStreamSession(const FFmpegStreamSession&) = delete;
    FFmpegStreamSession& operator=(const FFmpegStreamSession&) = delete;

    quint64 id() const { return _id; }

    const Settings& settings() const { return _settings; }

    void start();
    /// Has the thread end as soon as it can. Returns at once.
    void requestStop();
    /// Decodes and hands over frames while true. Off, the stream is still read. Any thread.
    void setDecoding(bool decoding);
    /// Any thread.
    Counters counters() const;

private:
    struct SentPacket
    {
        /// 0 without one, as FFmpeg makes it in MediaCodec's frames.
        int64_t timestamp = 0;
        FFmpegDecodeQueue::TimePoint frameStart;
        /// The display matrix, for a decoder whose frames come without: MediaCodec.
        std::optional<std::array<int32_t, 9>> matrix{};
    };

    static int _interrupt(void* opaque);

    void _run();
    /// Receives until a stop request (nullopt) or a failure.
    std::optional<Failure> _receive();
    /// _receive() for udp:// and udp265://.
    std::optional<Failure> _receiveRtp();
    /// @p frameStart: when the packet's frame started to arrive, if that is known.
    void _onVideoPacket(const AVStream& stream, AVPacket& packet, std::optional<FFmpegDecodeQueue::TimePoint> frameStart = std::nullopt);

    // The decoder's thread.
    /// Decodes what _onVideoPacket() queues, until _decodeQueue is closed or no decoder opens.
    void _runDecoder();
    void _decode(const AVPacket& packet, FFmpegDecodeQueue::TimePoint frameStart);
    /// Opens _decoder for _stream, in hardware where it can; the message why not otherwise. @p keyframe: the packet
    /// decoding starts at.
    std::optional<QString> _openDecoder(const AVPacket& keyframe);
    /// Closes _decoder, a hardware one that gives no pictures. The next keyframe opens another: in software, unless this
    /// one had @p worked.
    void _giveUpHardwareDecoder(bool worked);
    /// Hands over the frames the decoder has ready; how many.
    int _deliverFrames();
    /// Gives @p packet the display orientation its stream (H.264, H.265) has by then, which the decoder hands on to the
    /// packet's frame. FFmpeg gives it by itself only to the frame that carries it, and doesn't tell when it is cancelled.
    void _tellOrientation(const AVCodecParameters& parameters, AVPacket& packet);
    /// In low-latency mode, gives an H.264 @p packet H264FrameOrderHint's hint.
    void _hintFrameOrder(const AVCodecParameters& parameters, AVPacket& packet);
    /// Remembers @p packet, which the decoder took, for _takeSentPacket().
    void _noteSentPacket(const AVPacket& packet, FFmpegDecodeQueue::TimePoint frameStart);
    /// The packet @p frame was decoded from, by its timestamp: all that MediaCodec's frames carry of their packets.
    std::optional<SentPacket> _takeSentPacket(const AVFrame& frame);
    /// For a decoder that gives a packet's frame some milliseconds after it took the packet (MediaCodec): hands over
    /// what is ready, or waits for that frame rather than hand it over with the next packet, but never longer than
    /// half the time between packets, so that decoding keeps up with the stream.
    void _awaitFrame();

    const quint64 _id;
    const Settings _settings;
    Listener& _listener;
    FFmpegStreamRecorder& _recorder;
    StreamWatchdog& _watchdog;
    std::thread _thread;
    std::atomic<bool> _stopRequested{false};
    std::atomic<bool> _decodingWanted{false};
    std::atomic<quint64> _packets{0};
    std::atomic<quint64> _bytes{0};
    std::atomic<quint64> _framesDecoded{0};
    std::atomic<bool> _hardwareFrames{false};
    std::atomic<quint64> _rtpPacketsReceived{0};
    std::atomic<quint64> _rtpPacketsLost{0};
    std::atomic<qint64> _rtpJitterNs{-1};
    /// Noted on the session's thread.
    KeyframeIntervalMeter _keyframes;
    /// The arrival of the last packet; nullopt before the first. The session's thread.
    std::optional<FFmpegDecodeQueue::TimePoint> _lastArrival;
    /// Of the packets received: also of those the decoder doesn't get.
    DisplayOrientationTracker _orientation;
    /// For MediaCodec: FFmpeg's own decoders don't heed the frame buffers.
    H264FrameOrderHint _frameOrderHint{H264FrameOrderHint::FrameBuffers::Fewest};
    /// A packet got the hint: the parameter sets the decoder is opened with take it too.
    std::atomic<bool> _frameOrderHinted{false};

    /// The video stream, as the recorder and the decoder take it, as the demuxer may change its own while it reads.
    /// Set by the session's thread with the first packet, before it starts the decoder's.
    std::shared_ptr<const FFmpegStreamRecorder::Stream> _stream;
    FFmpegDecodeQueue _decodeQueue;
    /// The session's thread starts it with the first packet, and waits for it before it ends.
    std::thread _decodeThread;

    // The decoder's thread only.
    /// Shared with the frames of a MediaCodec decoder, which need it for as long as they live.
    std::shared_ptr<AVCodecContext> _decoder;
    /// FFmpegQtInternals::completeHardwareFrame()'s, of _decoder.
    FFmpegPointers::Buffer _hardwareFramesContext;
    /// _decoder gives its frames when they are ready, not as it takes their packets.
    bool _framesComeLater = false;
    /// Of _decoder; nullopt for one that decodes in software.
    std::optional<FFmpegHardwareDecoderCheck> _hardwareCheck;
    /// No hardware decoder is tried any more.
    bool _hardwareFailed = false;
    /// The packets _decoder took and gave no frame for yet.
    std::deque<SentPacket> _sentPackets;
    std::chrono::steady_clock::time_point _lastSendTime;
    /// The time between the packets the decoder took, smoothed; zero before the second.
    std::chrono::microseconds _packetInterval{0};
};
