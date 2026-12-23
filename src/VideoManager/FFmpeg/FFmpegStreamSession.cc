#include "FFmpegStreamSession.h"

#include <algorithm>
#include <cstring>

#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QLibrary>
#include <QtCore/QTemporaryFile>
#include <QtCore/QUrl>
#include <QtNetwork/QUdpSocket>
#ifdef Q_OS_ANDROID
#include <QtCore/QJniEnvironment>
#endif

#include "FFmpegError.h"
#include "FFmpegQtInternals.h"
#include "FFmpegVideoReceiver.h"
#include "QGCLoggingCategory.h"
#include "RtpFrameAssembler.h"
#include "StreamWatchdog.h"
#include "UdpReceiveBuffer.h"
#include "VideoDecoderOptions.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/buffer.h>
#include <libavutil/dict.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
#include <libavutil/mathematics.h>
#include <libavutil/mem.h>
#ifdef Q_OS_ANDROID
#include <libavcodec/jni.h>
#endif
}

namespace {

/// How long a wait for a packet lasts at most before a stop request is looked for, as FFmpeg's own do.
constexpr std::chrono::milliseconds kFFmpegReceiveWait{100};
/// How long a missing RTP packet over UDP is waited for in low-latency mode: less than a frame's time, which a link that
/// changes the order of packets seldom exceeds. Only a stream that lost a packet is delayed by it.
constexpr std::chrono::milliseconds kFFmpegLowLatencyReorderWait{20};
/// The largest UDP datagram.
constexpr qsizetype kFFmpegDatagramBytes = 65536;

/// How often a packet the decoder doesn't take yet is offered again, a millisecond apart.
constexpr int kFFmpegSendAttempts = 50;
/// A decoder's frame is waited for no longer than this, whatever the time between packets.
constexpr std::chrono::milliseconds kFFmpegFrameWaitLimit{20};
/// A longer time between two packets, as after a pause, counts as this in the smoothed one.
constexpr std::chrono::milliseconds kFFmpegPacketIntervalLimit{100};
/// More packets than a decoder holds at a time: one it gave no frame for by then gets none.
constexpr std::size_t kFFmpegSentPacketLimit = 64;

/// The hardware the decoder is tried on, in this order, before software.
#if defined(Q_OS_ANDROID)
constexpr AVHWDeviceType kFFmpegHardwareDevices[] = {AV_HWDEVICE_TYPE_MEDIACODEC};
#elif defined(Q_OS_LINUX)
constexpr AVHWDeviceType kFFmpegHardwareDevices[] = {AV_HWDEVICE_TYPE_VAAPI, AV_HWDEVICE_TYPE_CUDA};
#else
// Untried elsewhere: software decoding only.
constexpr AVHWDeviceType kFFmpegHardwareDevices[] = {AV_HWDEVICE_TYPE_NONE};
#endif

/// Gives the parameter sets in @p parameters, those a session description told, the hint the packets' got.
void ffmpegHintFrameOrder(AVCodecParameters& parameters)
{
    const QByteArray hinted = H264FrameOrderHint::give(QByteArrayView(parameters.extradata, parameters.extradata_size), H264FrameOrderHint::FrameBuffers::Fewest);
    auto* const extradata = hinted.isEmpty() ? nullptr : static_cast<uint8_t*>(av_mallocz(static_cast<size_t>(hinted.size()) + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!extradata) {
        return;
    }
    (void) std::memcpy(extradata, hinted.constData(), static_cast<size_t>(hinted.size()));
    av_free(parameters.extradata);
    parameters.extradata = extradata;
    parameters.extradata_size = static_cast<int>(hinted.size());
}

QString ffmpegHardwareName(AVHWDeviceType type)
{
    switch (type) {
    case AV_HWDEVICE_TYPE_VAAPI:
        return QStringLiteral("VA-API");
    case AV_HWDEVICE_TYPE_CUDA:
        return QStringLiteral("NVDEC");
    case AV_HWDEVICE_TYPE_MEDIACODEC:
        return QStringLiteral("MediaCodec");
    default:
        return QString::fromUtf8(av_hwdevice_get_type_name(type));
    }
}

/// FFmpeg may crash creating a device whose driver isn't there (seen by Qt: QFFmpeg::precheckDriver()), so the
/// NVIDIA driver and the library NVDEC needs are looked for first.
bool ffmpegHardwareDevicePresent(AVHWDeviceType type)
{
    if (type == AV_HWDEVICE_TYPE_CUDA) {
        if (!QFile::exists(QStringLiteral("/proc/driver/nvidia/version"))) {
            return false;
        }
        QLibrary nvcuvid(QStringLiteral("nvcuvid"), 1);
        const bool loaded = nvcuvid.load();
        (void) nvcuvid.unload();
        return loaded;
    }
    return type != AV_HWDEVICE_TYPE_NONE;
}

bool ffmpegDecoderTakesDevice(const AVCodec* codec, AVHWDeviceType type)
{
    for (int i = 0;; ++i) {
        const AVCodecHWConfig* const config = avcodec_get_hw_config(codec, i);
        if (!config) {
            return false;
        }
        if (((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) != 0) && (config->device_type == type)) {
            return true;
        }
    }
}

/// The decoder of @p codec that decodes on @p device: the one FFmpeg decodes the codec with, where it takes the
/// device (VA-API, NVDEC), else one that is the device's own (MediaCodec's are); null where there is none.
const AVCodec* ffmpegDecoderOn(AVCodecID codec, AVHWDeviceType device)
{
    const AVCodec* const standard = avcodec_find_decoder(codec);
    if (standard && ffmpegDecoderTakesDevice(standard, device)) {
        return standard;
    }
    void* position = nullptr;
    while (const AVCodec* const candidate = av_codec_iterate(&position)) {
        if ((candidate->id == codec) && (av_codec_is_decoder(candidate) != 0) && ffmpegDecoderTakesDevice(candidate, device)) {
            return candidate;
        }
    }
    return nullptr;
}

/// Has @p frame keep @p decoder alive. FFmpeg's MediaCodec decoder logs through its AVCodecContext whenever a
/// frame's buffer is released, also once the decoder is closed, and a frame on its way to the screen, or the last
/// one shown, outlives the session. A frame releases its opaque_ref after its buffer.
void ffmpegKeepDecoder(AVFrame& frame, const std::shared_ptr<AVCodecContext>& decoder)
{
    if (frame.opaque_ref) {
        return;
    }
    auto* const keeper = new std::shared_ptr<AVCodecContext>(decoder);
    frame.opaque_ref = av_buffer_create(
        reinterpret_cast<uint8_t*>(keeper), sizeof(*keeper), [](void*, uint8_t* data) { delete reinterpret_cast<std::shared_ptr<AVCodecContext>*>(data); }, nullptr, 0);
    if (!frame.opaque_ref) {
        delete keeper;
    }
}

/// Owns the options handed to an FFmpeg open call.
struct FFmpegOptions
{
    AVDictionary* dictionary = nullptr;

    FFmpegOptions() = default;
    FFmpegOptions(const FFmpegOptions&) = delete;
    FFmpegOptions& operator=(const FFmpegOptions&) = delete;

    ~FFmpegOptions() { av_dict_free(&dictionary); }

    void set(const char* key, const char* value) { (void) av_dict_set(&dictionary, key, value, 0); }

    void set(const char* key, int64_t value) { (void) av_dict_set_int(&dictionary, key, value, 0); }
};

/// The codec's name as the other receivers' statistics give it.
QString ffmpegCodecName(AVCodecID codec)
{
    switch (codec) {
    case AV_CODEC_ID_H264:
        return QStringLiteral("H.264");
    case AV_CODEC_ID_HEVC:
        return QStringLiteral("H.265");
    case AV_CODEC_ID_AV1:
        return QStringLiteral("AV1");
    case AV_CODEC_ID_VP8:
        return QStringLiteral("VP8");
    case AV_CODEC_ID_VP9:
        return QStringLiteral("VP9");
    case AV_CODEC_ID_MJPEG:
        return QStringLiteral("MJPEG");
    case AV_CODEC_ID_MPEG2VIDEO:
        return QStringLiteral("MPEG-2");
    case AV_CODEC_ID_MPEG4:
        return QStringLiteral("MPEG-4");
    default:
        return QString::fromUtf8(avcodec_get_name(codec));
    }
}

QString ffmpegTranslate(const char* text)
{
    return QCoreApplication::translate("FFmpegVideoReceiver", text);
}

}  // namespace

FFmpegStreamSession::FFmpegStreamSession(quint64 id, const Settings& settings, Listener& listener, FFmpegStreamRecorder& recorder, StreamWatchdog& watchdog)
    : _id(id)
    , _settings(settings)
    , _listener(listener)
    , _recorder(recorder)
    , _watchdog(watchdog)
{}

FFmpegStreamSession::~FFmpegStreamSession()
{
    requestStop();
    if (_thread.joinable()) {
        _thread.join();
    }
}

void FFmpegStreamSession::start()
{
    if (!_thread.joinable()) {
        _thread = std::thread([this] { _run(); });
    }
}

void FFmpegStreamSession::requestStop()
{
    _stopRequested.store(true);
}

void FFmpegStreamSession::setDecoding(bool decoding)
{
    _decodingWanted.store(decoding);
}

FFmpegStreamSession::Counters FFmpegStreamSession::counters() const
{
    Counters counters{
        .packets = _packets.load(),
        .bytes = _bytes.load(),
        .framesDecoded = _framesDecoded.load(),
        .framesSkipped = _decodeQueue.skipped(),
        .hardwareFrames = _hardwareFrames.load(),
        .keyframeIntervalMs = _keyframes.intervalMs()};
    const std::optional<VideoStreamUri::Transport> transport = _settings.source.transport;
    if ((transport == VideoStreamUri::Transport::RtpUdpH264) || (transport == VideoStreamUri::Transport::RtpUdpH265)) {
        counters.rtp = VideoStreamStatsMeter::RtpCounters{.packetsReceived = _rtpPacketsReceived.load(), .packetsLost = _rtpPacketsLost.load()};
        const qint64 jitterNs = _rtpJitterNs.load();
        counters.jitterMs = (jitterNs >= 0) ? (static_cast<double>(jitterNs) / 1e6) : -1.0;
    }
    return counters;
}

int FFmpegStreamSession::_interrupt(void* opaque)
{
    return static_cast<const FFmpegStreamSession*>(opaque)->_stopRequested.load() ? 1 : 0;
}

void FFmpegStreamSession::_run()
{
    std::optional<Failure> failure = _receive();
    // An open or read the stop interrupted fails, which is no failure of the stream.
    if (_stopRequested.load()) {
        failure.reset();
    }
    _decodeQueue.close();
    if (_decodeThread.joinable()) {
        _decodeThread.join();
    }
    _listener.onSessionEnded(_id, failure);
}

std::optional<FFmpegStreamSession::Failure> FFmpegStreamSession::_receive()
{
    const VideoStreamUri::FFmpegSource& source = _settings.source;
    using VideoStreamUri::Transport;
    if ((source.transport == Transport::RtpUdpH264) || (source.transport == Transport::RtpUdpH265)) {
        return _receiveRtp();
    }
    const bool rtsp = (source.transport == Transport::Rtsp);

    FFmpegOptions options;
    options.set("fflags", "nobuffer");
    if (rtsp) {
        options.set("allowed_media_types", "video");
        // How long a packet that arrives out of order is waited for, as GStreamer's RTP jitter buffer would.
        options.set("max_delay", _settings.lowLatency ? int64_t{0} : int64_t{_settings.rtpJitterLatencyMs} * 1000);
    }
    if (rtsp || (source.transport == Transport::MpegTsUdp)) {
        options.set("buffer_size", int64_t{udpReceiveBufferSize()});
    }
    if (source.rtspOverTcp) {
        options.set("rtsp_transport", "tcp");
    }
    if (source.takesNetworkTimeout()) {
        options.set("timeout", std::chrono::duration_cast<std::chrono::microseconds>(_settings.networkTimeout).count());
    }
    QUrl url = source.url;
    // FFmpeg reads it as it connects.
    QTemporaryFile trustedCertificate;
    if (!_settings.trustedCertificate.isNull()) {
        if (!trustedCertificate.open() || (trustedCertificate.write(_settings.trustedCertificate.toPem()) < 0) || !trustedCertificate.flush()) {
            return Failure{trustedCertificate.errorString()};
        }
        options.set("ca_file", QFile::encodeName(trustedCertificate.fileName()).constData());
        // An empty name leaves the certificate's unchecked. FFmpeg takes one only for a server given by its address.
        options.set("verifyhost", "");
        if (QHostAddress(url.host()).isNull()) {
            url.setHost(_settings.trustedAddress.toString());
        }
    } else if (!source.transport || (url.scheme() == QLatin1String("rtsps"))) {
        if (const QByteArray caBundle = FFmpegQtInternals::caBundleFile(); !caBundle.isEmpty()) {
            options.set("ca_file", caBundle.constData());
        }
    }

    FFmpegPointers::Input input(avformat_alloc_context());
    if (!input) {
        return Failure{ffmpegErrorString(AVERROR(ENOMEM))};
    }
    input->interrupt_callback.callback = &FFmpegStreamSession::_interrupt;
    input->interrupt_callback.opaque = this;

    qCDebug(FFmpegVideoReceiverLog) << "Opening" << _settings.redactedUri;
    AVFormatContext* opened = input.release();
    const int openResult = avformat_open_input(&opened, url.toEncoded().constData(), nullptr, &options.dictionary);
    input.reset(opened);
    if (openResult < 0) {
        const bool permanent = (openResult == AVERROR_PROTOCOL_NOT_FOUND) || (openResult == AVERROR_DEMUXER_NOT_FOUND);
        return Failure{ffmpegErrorString(openResult), permanent};
    }

    // The streams are known from the SDP or from what was read to open the input, but an MPEG-TS stream can announce
    // its video later. The decoder takes the picture's size and parameters from the stream itself, so there is no
    // avformat_find_stream_info(): it would read, and drop, the stream up to its next keyframe at least.
    int videoStream = av_find_best_stream(input.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    FFmpegPointers::Packet packet(av_packet_alloc());
    if (!packet) {
        return Failure{ffmpegErrorString(AVERROR(ENOMEM))};
    }
    while (!_stopRequested.load()) {
        const int readResult = av_read_frame(input.get(), packet.get());
        if (readResult == AVERROR(EAGAIN)) {
            continue;
        }
        if (readResult < 0) {
            return Failure{(readResult == AVERROR_EOF) ? ffmpegTranslate("the stream ended") : ffmpegErrorString(readResult)};
        }
        if ((videoStream < 0) && (packet->stream_index >= 0) && (static_cast<unsigned>(packet->stream_index) < input->nb_streams) &&
            (input->streams[packet->stream_index]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)) {
            videoStream = packet->stream_index;
        }
        if ((videoStream >= 0) && (packet->stream_index == videoStream)) {
            _onVideoPacket(*input->streams[videoStream], *packet);
        }
        av_packet_unref(packet.get());
    }
    return std::nullopt;
}

std::optional<FFmpegStreamSession::Failure> FFmpegStreamSession::_receiveRtp()
{
    const VideoStreamUri::FFmpegSource& source = _settings.source;
    const bool h265 = (source.transport == VideoStreamUri::Transport::RtpUdpH265);

    // The stream as libavformat would describe it, and its parser, which tells the keyframes of whole frames.
    const FFmpegPointers::Input description(avformat_alloc_context());
    AVStream* const stream = description ? avformat_new_stream(description.get(), nullptr) : nullptr;
    const FFmpegPointers::Packet packet(av_packet_alloc());
    const FFmpegPointers::CodecContext context(avcodec_alloc_context3(nullptr));
    const AVCodecID codec = h265 ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
    const FFmpegPointers::Parser parser(av_parser_init(codec));
    if (!stream || !packet || !context || !parser) {
        return Failure{ffmpegErrorString(AVERROR(ENOMEM))};
    }
    stream->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
    stream->codecpar->codec_id = codec;
    stream->time_base = AVRational{1, RtpFrameAssembler::kClockRate};
    context->codec_id = codec;
    context->codec_type = AVMEDIA_TYPE_VIDEO;
    parser->flags |= PARSER_FLAG_COMPLETE_FRAMES;

    qCDebug(FFmpegVideoReceiverLog) << "Listening for" << _settings.redactedUri;
    // Used without an event loop, which this thread doesn't have.
    QUdpSocket socket;
    const QHostAddress group(source.host);
    const bool multicast = group.isMulticast();
    if (!socket.bind(QHostAddress::AnyIPv4, static_cast<quint16>(source.port),
                     multicast ? (QAbstractSocket::ShareAddress | QAbstractSocket::ReuseAddressHint) : QAbstractSocket::DontShareAddress) ||
        (multicast && !socket.joinMulticastGroup(group))) {
        return Failure{socket.errorString()};
    }
    socket.setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, udpReceiveBufferSize());

    const std::chrono::milliseconds jitterLatency(_settings.rtpJitterLatencyMs);
    RtpFrameAssembler frames(h265, _settings.lowLatency ? std::min(jitterLatency, kFFmpegLowLatencyReorderWait) : jitterLatency);
    QByteArray datagram(kFFmpegDatagramBytes, Qt::Uninitialized);
    const auto handOver = [&] {
        _rtpPacketsReceived.store(frames.packetsReceived());
        _rtpPacketsLost.store(frames.packetsLost());
        _rtpJitterNs.store(frames.jitterNs().value_or(-1));
        while (const std::optional<RtpFrameAssembler::Frame> frame = frames.takeFrame()) {
            if (av_new_packet(packet.get(), static_cast<int>(frame->data.size())) < 0) {
                continue;
            }
            (void) std::memcpy(packet->data, frame->data.constData(), static_cast<size_t>(frame->data.size()));
            packet->pts = frame->timestamp;
            packet->dts = frame->timestamp;
            uint8_t* parsed = nullptr;
            int parsedSize = 0;
            (void) av_parser_parse2(parser.get(), context.get(), &parsed, &parsedSize, packet->data, packet->size, packet->pts, packet->dts, 0);
            packet->flags = (parser->key_frame == 1) ? AV_PKT_FLAG_KEY : 0;
            _onVideoPacket(*stream, *packet, frame->start);
            av_packet_unref(packet.get());
        }
    };
    while (!_stopRequested.load()) {
        std::chrono::milliseconds wait = kFFmpegReceiveWait;
        if (const std::optional<RtpFrameAssembler::TimePoint> deadline = frames.deadline()) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(*deadline - std::chrono::steady_clock::now());
            wait = std::clamp(left, std::chrono::milliseconds::zero(), wait);
        }
        if (!socket.hasPendingDatagrams() && !socket.waitForReadyRead(static_cast<int>(wait.count())) && (socket.error() != QAbstractSocket::SocketTimeoutError)) {
            return Failure{socket.errorString()};
        }
        while (!_stopRequested.load() && socket.hasPendingDatagrams()) {
            const qint64 size = socket.readDatagram(datagram.data(), datagram.size());
            if (size < 0) {
                break;
            }
            frames.push(QByteArrayView(datagram.constData(), size), std::chrono::steady_clock::now());
            handOver();
        }
        frames.giveUpWaiting(std::chrono::steady_clock::now());
        handOver();
    }
    return std::nullopt;
}

void FFmpegStreamSession::_onVideoPacket(const AVStream& stream, AVPacket& packet, std::optional<FFmpegDecodeQueue::TimePoint> frameStart)
{
    const bool first = (_packets.fetch_add(1) == 0);
    _bytes.fetch_add(static_cast<quint64>(std::max(packet.size, 0)));
    (void) _watchdog.noteSourceFrame(StreamWatchdog::now());
    if (first) {
        _listener.onSessionStreaming(_id, ffmpegCodecName(stream.codecpar->codec_id));
    }
    const int64_t timestamp = (packet.pts != AV_NOPTS_VALUE) ? packet.pts : packet.dts;
    if (((packet.flags & AV_PKT_FLAG_KEY) != 0) && (timestamp != AV_NOPTS_VALUE) && (stream.time_base.den > 0)) {
        _keyframes.note(std::chrono::nanoseconds(av_rescale_q(timestamp, stream.time_base, AVRational{1, 1000000000})));
    }
    if (!_stream) {
        auto received = std::make_shared<FFmpegStreamRecorder::Stream>();
        received->parameters.reset(avcodec_parameters_alloc());
        if (!received->parameters || (avcodec_parameters_copy(received->parameters.get(), stream.codecpar) < 0)) {
            return;
        }
        received->timeBaseNum = stream.time_base.num;
        received->timeBaseDen = stream.time_base.den;
        _stream = std::move(received);
        _decodeThread = std::thread([this] { _runDecoder(); });
    }
    _recorder.write(_id, _stream, packet);
    _tellOrientation(*stream.codecpar, packet);
    _hintFrameOrder(*stream.codecpar, packet);
    const auto arrival = std::chrono::steady_clock::now();
    const std::optional<FFmpegDecodeQueue::TimePoint> lastArrival = std::exchange(_lastArrival, arrival);
    if (_decodingWanted.load()) {
        // FFmpeg's parser gives out an H.264 or H.265 frame as the next one starts to arrive: this one started as the last
        // one came out.
        const bool parsed = (stream.codecpar->codec_id == AV_CODEC_ID_H264) || (stream.codecpar->codec_id == AV_CODEC_ID_HEVC);
        _decodeQueue.push(packet, arrival, (parsed && !frameStart) ? lastArrival : frameStart);
    } else {
        _decodeQueue.drop();
    }
}

void FFmpegStreamSession::_tellOrientation(const AVCodecParameters& parameters, AVPacket& packet)
{
    const bool h265 = (parameters.codec_id == AV_CODEC_ID_HEVC);
    if (!h265 && (parameters.codec_id != AV_CODEC_ID_H264)) {
        return;
    }
    // A configuration record starts with its version, 1, and the parameter sets of a byte-stream with a start code.
    const QByteArrayView configuration(parameters.extradata, parameters.extradata_size);
    const std::optional<H26xLayout> layout = (!configuration.isEmpty() && (configuration.front() == 1)) ? H26xLayout::of(configuration, h265) : H26xLayout{.h265 = h265};
    const std::optional<DisplayOrientation> orientation = layout ? _orientation.follow(QByteArrayView(packet.data, packet.size), *layout) : std::nullopt;
    if (!orientation) {
        return;
    }
    constexpr std::size_t kMatrixSize = 9 * sizeof(int32_t);
    if (auto* const matrix = reinterpret_cast<int32_t*>(av_packet_new_side_data(&packet, AV_PKT_DATA_DISPLAYMATRIX, kMatrixSize))) {
        // The matrix turns first and then mirrors, where a turn goes the other way than ahead of the mirroring.
        const double clockwise = orientation->clockwiseQuarters * 90;
        av_display_rotation_set(matrix, orientation->mirrored ? -clockwise : clockwise);
        av_display_matrix_flip(matrix, orientation->mirrored ? 1 : 0, 0);
    }
}

void FFmpegStreamSession::_hintFrameOrder(const AVCodecParameters& parameters, AVPacket& packet)
{
    // A configuration record, which starts with 1, goes with length-prefixed packets rather than a byte-stream.
    const bool byteStream = (parameters.extradata_size <= 0) || (parameters.extradata[0] != 1);
    if (!_settings.lowLatency || (parameters.codec_id != AV_CODEC_ID_H264) || !byteStream) {
        return;
    }
    const QByteArray hinted = _frameOrderHint.follow(QByteArrayView(packet.data, packet.size));
    if (hinted.isEmpty()) {
        return;
    }
    // In a buffer of its own: the recorder has a reference to the packet's.
    AVBufferRef* const buffer = av_buffer_allocz(static_cast<size_t>(hinted.size()) + AV_INPUT_BUFFER_PADDING_SIZE);
    if (!buffer) {
        return;
    }
    (void) std::memcpy(buffer->data, hinted.constData(), static_cast<size_t>(hinted.size()));
    av_buffer_unref(&packet.buf);
    packet.buf = buffer;
    packet.data = buffer->data;
    packet.size = static_cast<int>(hinted.size());
    _frameOrderHinted.store(true);
}

void FFmpegStreamSession::_runDecoder()
{
    while (const std::optional<FFmpegDecodeQueue::Entry> entry = _decodeQueue.pop()) {
        if (!_decoder) {
            if (const std::optional<QString> error = _openDecoder(*entry->packet)) {
                qCWarning(FFmpegVideoReceiverLog) << "Can't decode" << _settings.redactedUri << ":" << *error;
                _decodeQueue.close();
                _listener.onSessionDecoderFailed(_id, *error);
                break;
            }
            _decodeQueue.noteDecoderOpened();
        } else if (entry->afterGap) {
            avcodec_flush_buffers(_decoder.get());
            _sentPackets.clear();
        }
        _decode(*entry->packet, entry->frameStart);
        if (_hardwareCheck && _hardwareCheck->failed(std::chrono::steady_clock::now())) {
            _giveUpHardwareDecoder(_hardwareCheck->worked());
        }
    }
    _decoder.reset();
    _hardwareFramesContext.reset();
}

void FFmpegStreamSession::_giveUpHardwareDecoder(bool worked)
{
    _hardwareFailed = !worked;
    qCWarning(FFmpegVideoReceiverLog) << "The hardware decoder" << _decoder->codec->name << "gives no pictures of" << _settings.redactedUri << ":"
                                      << (worked ? "opening it again" : "decoding in software");
    _hardwareCheck.reset();
    _decoder.reset();
    _hardwareFramesContext.reset();
    _sentPackets.clear();
    _decodeQueue.skipToKeyframe();
}

void FFmpegStreamSession::_decode(const AVPacket& packet, FFmpegDecodeQueue::TimePoint frameStart)
{
    if (_hardwareCheck) {
        _hardwareCheck->notePacket(std::chrono::steady_clock::now(), (packet.flags & AV_PKT_FLAG_KEY) != 0);
    }
    int sent = avcodec_send_packet(_decoder.get(), &packet);
    // A decoder that gives its frames when they are ready takes no packet while it is full of them.
    for (int attempt = 1; (sent == AVERROR(EAGAIN)) && (attempt < kFFmpegSendAttempts) && !_stopRequested.load(); ++attempt) {
        (void) _deliverFrames();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        sent = avcodec_send_packet(_decoder.get(), &packet);
    }
    if (sent < 0) {
        qCDebug(FFmpegVideoReceiverLog) << "Decoder refused a packet:" << ffmpegErrorString(sent);
        if (_hardwareCheck && (sent != AVERROR_INVALIDDATA)) {
            _hardwareCheck->noteError();
        }
        if (sent == AVERROR(EAGAIN)) {
            // Without this packet the pictures that follow are damaged, up to the next keyframe.
            _decodeQueue.skipToKeyframe();
        }
    }
    if (sent >= 0) {
        _noteSentPacket(packet, frameStart);
    }
    if (_framesComeLater && (sent >= 0)) {
        _awaitFrame();
    } else {
        (void) _deliverFrames();
    }
}

void FFmpegStreamSession::_noteSentPacket(const AVPacket& packet, FFmpegDecodeQueue::TimePoint frameStart)
{
    SentPacket sent{.timestamp = (packet.pts != AV_NOPTS_VALUE) ? packet.pts : 0, .frameStart = frameStart};
    std::size_t size = 0;
    const uint8_t* const matrix = _framesComeLater ? av_packet_get_side_data(&packet, AV_PKT_DATA_DISPLAYMATRIX, &size) : nullptr;
    if (matrix && (size >= sizeof(*sent.matrix))) {
        (void) std::memcpy(sent.matrix.emplace().data(), matrix, sizeof(*sent.matrix));
    }
    _sentPackets.push_back(sent);
    if (_sentPackets.size() > kFFmpegSentPacketLimit) {
        _sentPackets.pop_front();
    }
}

std::optional<FFmpegStreamSession::SentPacket> FFmpegStreamSession::_takeSentPacket(const AVFrame& frame)
{
    const int64_t timestamp = (frame.pts != AV_NOPTS_VALUE) ? frame.pts : 0;
    const auto sent = std::ranges::find(_sentPackets, timestamp, &SentPacket::timestamp);
    if (sent == _sentPackets.end()) {
        return std::nullopt;
    }
    const SentPacket packet = *sent;
    (void) _sentPackets.erase(sent);
    return packet;
}

void FFmpegStreamSession::_awaitFrame()
{
    const auto now = std::chrono::steady_clock::now();
    if (_lastSendTime != std::chrono::steady_clock::time_point{}) {
        const auto interval = std::min<std::chrono::microseconds>(std::chrono::duration_cast<std::chrono::microseconds>(now - _lastSendTime), kFFmpegPacketIntervalLimit);
        _packetInterval = (_packetInterval.count() == 0) ? interval : ((_packetInterval * 7) + interval) / 8;
    }
    _lastSendTime = now;
    const auto deadline = now + std::min<std::chrono::microseconds>(_packetInterval / 2, kFFmpegFrameWaitLimit);
    // A frame that is ready at once is an earlier packet's, whose own didn't come within the wait: this packet's
    // wouldn't either.
    while ((_deliverFrames() == 0) && !_stopRequested.load() && (std::chrono::steady_clock::now() < deadline)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

std::optional<QString> FFmpegStreamSession::_openDecoder(const AVPacket& keyframe)
{
    const AVCodecParameters& received = *_stream->parameters;
    const AVCodec* const standard = avcodec_find_decoder(received.codec_id);

    const auto open = [this, &received, &keyframe](const AVCodec* codec, AVHWDeviceType device) -> FFmpegPointers::CodecContext {
        const AVCodecParameters* parameters = &received;
        FFmpegPointers::CodecParameters completed;
        if (device == AV_HWDEVICE_TYPE_MEDIACODEC) {
            // MediaCodec is set up with the picture's size and parameter sets, which the parameters of a stream
            // that wasn't probed (_receive()) lack.
            completed.reset(avcodec_parameters_alloc());
            if (!completed || (avcodec_parameters_copy(completed.get(), &received) < 0)) {
                return {};
            }
            FFmpegStreamRecorder::completeParameters(*completed, keyframe);
            if (_frameOrderHinted.load()) {
                ffmpegHintFrameOrder(*completed);
            }
            parameters = completed.get();
        }
        FFmpegPointers::CodecContext context(avcodec_alloc_context3(codec));
        if (!context || (avcodec_parameters_to_context(context.get(), parameters) < 0)) {
            return {};
        }
        context->pkt_timebase = AVRational{_stream->timeBaseNum, _stream->timeBaseDen};
        if (device != AV_HWDEVICE_TYPE_NONE) {
#ifdef Q_OS_ANDROID
            // FFmpeg reaches MediaCodec through the Java VM. Qt's FFmpeg plugin gives it one as it is loaded; given
            // here as well, the receiver doesn't depend on that.
            if (av_jni_set_java_vm(QJniEnvironment::javaVM(), nullptr) < 0) {
                return {};
            }
#endif
            AVBufferRef* deviceContext = nullptr;
            if (av_hwdevice_ctx_create(&deviceContext, device, nullptr, nullptr, 0) < 0) {
                return {};
            }
            context->hw_device_ctx = deviceContext;
            // As Qt's player: a stream above the level the hardware reports is still tried on it.
            context->hwaccel_flags |= AV_HWACCEL_FLAG_IGNORE_LEVEL;
            context->thread_count = 1;
        } else if (_settings.softwareDecoderThreads > 1) {
            // Each frame thread holds a frame back.
            context->thread_type = FF_THREAD_FRAME;
            context->thread_count = std::min(_settings.softwareDecoderThreads, kMaxDecoderFrameThreads);
        } else {
            context->thread_type = FF_THREAD_SLICE;
            context->thread_count = 0;
        }
        if (_settings.lowLatency) {
            context->flags |= AV_CODEC_FLAG_LOW_DELAY;
        }
        if (received.codec_id == AV_CODEC_ID_HEVC) {
            // FFmpeg would keep back every picture after a lost one, up to the next keyframe; its H.264 decoder doesn't.
            context->flags |= AV_CODEC_FLAG_OUTPUT_CORRUPT;
        }
        FFmpegQtInternals::chooseFormatsAsQt(*context);
        if (avcodec_open2(context.get(), codec, nullptr) < 0) {
            return {};
        }
        return context;
    };

    DecoderInfo info;
    _framesComeLater = false;
    if (_settings.hardwareDecoding && !_hardwareFailed) {
        for (const AVHWDeviceType device : kFFmpegHardwareDevices) {
            const AVCodec* const codec = ffmpegHardwareDevicePresent(device) ? ffmpegDecoderOn(received.codec_id, device) : nullptr;
            if (!codec) {
                continue;
            }
            if (!(_decoder = open(codec, device))) {
                qCDebug(FFmpegVideoReceiverLog) << codec->name << "didn't open on" << ffmpegHardwareName(device);
                continue;
            }
            info.name = QString::fromUtf8(codec->name);
            if (codec == standard) {
                info.name += QStringLiteral(" (%1)").arg(ffmpegHardwareName(device));
            }
            info.hardware = true;
            _hardwareCheck.emplace();
            _framesComeLater = (device == AV_HWDEVICE_TYPE_MEDIACODEC);
            break;
        }
    }
    if (!_decoder) {
        if (!standard) {
            return ffmpegTranslate("no decoder for %1").arg(QString::fromUtf8(avcodec_get_name(received.codec_id)));
        }
        info.name = QString::fromUtf8(standard->name);
        _decoder = open(standard, AV_HWDEVICE_TYPE_NONE);
    }
    if (!_decoder) {
        return ffmpegTranslate("the %1 decoder didn't open").arg(info.name);
    }
    qCDebug(FFmpegVideoReceiverLog) << "Decoding" << _settings.redactedUri << "with" << info.name;
    _listener.onSessionDecoder(_id, info);
    return std::nullopt;
}

int FFmpegStreamSession::_deliverFrames()
{
    int delivered = 0;
    while (true) {
        FFmpegPointers::Frame frame(av_frame_alloc());
        const int received = frame ? avcodec_receive_frame(_decoder.get(), frame.get()) : AVERROR(ENOMEM);
        if (received < 0) {
            if (_hardwareCheck && (received != AVERROR(EAGAIN)) && (received != AVERROR_EOF) && (received != AVERROR_INVALIDDATA)) {
                _hardwareCheck->noteError();
            }
            return delivered;
        }
        ++delivered;
        if (_hardwareCheck) {
            _hardwareCheck->notePicture();
        }
        _framesDecoded.fetch_add(1);
        if (frame->format == AV_PIX_FMT_MEDIACODEC) {
            ffmpegKeepDecoder(*frame, _decoder);
        }
        const std::optional<SentPacket> sent = _takeSentPacket(*frame);
        if (sent && sent->matrix) {
            if (AVFrameSideData* const sideData = av_frame_new_side_data(frame.get(), AV_FRAME_DATA_DISPLAYMATRIX, sizeof(*sent->matrix))) {
                (void) std::memcpy(sideData->data, sent->matrix->data(), sizeof(*sent->matrix));
            }
        }
        FFmpegQtInternals::completeHardwareFrame(*_decoder, *frame, _hardwareFramesContext);
        _hardwareFrames.store(frame->hw_frames_ctx != nullptr);
        const int64_t timestamp = frame->best_effort_timestamp;
        const AVRational timeBase = _decoder->pkt_timebase;
        QVideoFrame videoFrame = FFmpegQtInternals::videoFrame(std::move(frame), _settings.squarePixels);
        if ((timestamp != AV_NOPTS_VALUE) && (timeBase.den > 0)) {
            videoFrame.setStartTime(av_rescale_q(timestamp, timeBase, AVRational{1, 1000000}));
        }
        if (videoFrame.isValid()) {
            _listener.onSessionFrame(_id, std::move(videoFrame), sent ? std::optional(sent->frameStart) : std::nullopt);
        }
    }
}
