#include "FFmpegVideoReceiverStreamTest.h"

#include <algorithm>
#include <chrono>
#include <memory>

#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtMultimedia/QVideoSink>
#include <QtNetwork/QNetworkDatagram>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QUdpSocket>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "FFmpegPointers.h"
#include "FFmpegStreamSession.h"
#include "FFmpegVideoReceiver.h"
#include "GStreamerTestHelpers.h"
#include "MockVideoStreamServer.h"
#include "SettingsManager.h"
#include "UdpReceiveBuffer.h"
#include "VideoBackend.h"
#include "VideoSettings.h"
#include "VideoStreamStats.h"
#include "VideoTestHelpers.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

using VideoTestHelpers::reserveUdpPort;

namespace {

/// What libavformat reads of a recording's video.
struct RecordedVideo
{
    bool readable = false;
    AVCodecID codec = AV_CODEC_ID_NONE;
    QSize size;
    int frames = 0;
    /// From the first frame's time to the last's.
    qint64 durationMs = 0;
};

RecordedVideo readRecording(const QString& file)
{
    RecordedVideo video;
    AVFormatContext* context = nullptr;
    if (avformat_open_input(&context, QFile::encodeName(file).constData(), nullptr, nullptr) < 0) {
        return video;
    }
    const FFmpegPointers::Input input(context);
    if (avformat_find_stream_info(input.get(), nullptr) < 0) {
        return video;
    }
    const int index = av_find_best_stream(input.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (index < 0) {
        return video;
    }
    const AVCodecParameters* const parameters = input->streams[index]->codecpar;
    video.codec = parameters->codec_id;
    video.size = QSize(parameters->width, parameters->height);
    const AVRational timeBase = input->streams[index]->time_base;
    int64_t first = AV_NOPTS_VALUE;
    int64_t last = AV_NOPTS_VALUE;
    const FFmpegPointers::Packet packet(av_packet_alloc());
    while (av_read_frame(input.get(), packet.get()) >= 0) {
        if (packet->stream_index == index) {
            ++video.frames;
            if (packet->pts != AV_NOPTS_VALUE) {
                first = (first == AV_NOPTS_VALUE) ? packet->pts : std::min(first, packet->pts);
                last = (last == AV_NOPTS_VALUE) ? packet->pts : std::max(last, packet->pts);
            }
        }
        av_packet_unref(packet.get());
    }
    if (first != AV_NOPTS_VALUE) {
        video.durationMs = av_rescale_q(last - first, timeBase, AVRational{1, 1000});
    }
    video.readable = true;
    return video;
}

using FFmpegReceiverUnderTest = VideoTestHelpers::PlayingReceiver<FFmpegVideoReceiver>;

}  // namespace

void FFmpegVideoReceiverStreamTest::sampleOften(FFmpegVideoReceiver& receiver)
{
    receiver._sampleInterval = std::chrono::milliseconds(200);
}

bool FFmpegVideoReceiverStreamTest::_sessionsEnded(const FFmpegVideoReceiver& receiver)
{
    return !receiver._session && receiver._endingSessions.empty();
}

void FFmpegVideoReceiverStreamTest::_ignoreRtspServerLogs()
{
    // As in QtMultimediaVideoReceiverStreamTest: a gst-rtsp-server defect, seen on a loaded macOS host.
    ignoreLogMessage("Video.GStreamer.GStreamerLogging", QtWarningMsg, QRegularExpression(QStringLiteral("poll\\(2\\) failed due to: Bad file descriptor")));
}

void FFmpegVideoReceiverStreamTest::_testChosenByBackendSetting()
{
    Fact* const backend = SettingsManager::instance()->videoSettings()->videoBackend();
    QVERIFY(backend->enumValues().contains(QVariant(VideoSettings::VideoBackendFFmpeg)));
    VideoTestHelpers::FactRestorer facts;
    facts.set(backend, VideoSettings::VideoBackendFFmpeg);
    const std::unique_ptr<VideoReceiver> receiver(VideoBackend::instance().createReceiver(nullptr));
    QVERIFY(qobject_cast<FFmpegVideoReceiver*>(receiver.get()));
}

void FFmpegVideoReceiverStreamTest::_testPlaysMockStreams_data()
{
    QTest::addColumn<int>("streamType");
    QTest::addColumn<bool>("overTcp");
    QTest::addColumn<bool>("softwareDecoding");
    QTest::addColumn<QString>("codec");

    using StreamType = MockVideoStreamServer::StreamType;
    const QString h264 = QStringLiteral("H.264");
    QTest::newRow("rtp h264 udp") << int(StreamType::RtpUdpH264) << false << false << h264;
    QTest::newRow("rtp h264 udp, software decoder") << int(StreamType::RtpUdpH264) << false << true << h264;
    QTest::newRow("rtp h265 udp") << int(StreamType::RtpUdpH265) << false << false << QStringLiteral("H.265");
    QTest::newRow("mpeg-ts udp") << int(StreamType::MpegTsUdp) << false << false << h264;
    QTest::newRow("mpeg-ts tcp") << int(StreamType::MpegTsTcp) << false << false << h264;
    QTest::newRow("rtsp") << int(StreamType::RtspH264) << false << false << h264;
    QTest::newRow("rtsp over tcp") << int(StreamType::RtspH264) << true << false << h264;
}

void FFmpegVideoReceiverStreamTest::_testPlaysMockStreams()
{
    QFETCH(int, streamType);
    QFETCH(bool, overTcp);
    QFETCH(bool, softwareDecoding);
    QFETCH(QString, codec);

    using StreamType = MockVideoStreamServer::StreamType;
    const auto type = static_cast<StreamType>(streamType);
    if (!MockVideoStreamServer::isStreamTypeAvailable(type)) {
        QSKIP("This GStreamer install lacks the stream type's encoder or muxer");
    }

    // For UDP the receiver listens and the server sends to it; servers listen on a free port.
    MockVideoStreamServer server;
    const bool receiverListens = (type == StreamType::RtpUdpH264) || (type == StreamType::RtpUdpH265) || (type == StreamType::MpegTsUdp);
    QVERIFY(server.start(type, QStringLiteral("127.0.0.1"), receiverListens ? reserveUdpPort(*this) : 0));
    QUrl uri(server.servedUri());
    if (overTcp) {
        uri.setScheme(QStringLiteral("rtspt"));
    }

    _ignoreRtspServerLogs();
    FFmpegReceiverUnderTest stream(uri.toString());
    VideoReceiver::DisplayConfig display;
    display.gpuZeroCopy = !softwareDecoding;
    stream.receiver->setDisplayConfig(display);
    sampleOften(*stream.receiver);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForDisplay());
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Streaming);
    QCOMPARE(stream.receiver->videoSize(), QSize(1280, 720));
    // The server sends a keyframe a second.
    QTRY_VERIFY_WITH_TIMEOUT(stream.receiver->stats().keyframeIntervalMs > 0, TestTimeout::longMs());
    const VideoStreamStats stats = stream.receiver->stats();
    QVERIFY2((stats.keyframeIntervalMs > 500) && (stats.keyframeIntervalMs < 2000), qPrintable(QString::number(stats.keyframeIntervalMs)));
    QCOMPARE(stats.codec, codec);
    QVERIFY(!stats.decoder.isEmpty());
    QVERIFY(stats.fps > 0);
    QVERIFY(stats.bitrateKbps > 0);
    QVERIFY2((stats.latencyMs > 0) && (stats.latencyMs < 1000), qPrintable(QString::number(stats.latencyMs)));
    QVERIFY(stats.uptimeMs > 0);
    const bool countsPackets = (type == StreamType::RtpUdpH264) || (type == StreamType::RtpUdpH265);
    QCOMPARE(stats.hasRtpStats(), countsPackets);
    QCOMPARE(stats.jitterMs >= 0, countsPackets);
    if (softwareDecoding) {
        QVERIFY(!stats.hardwareDecoder);
        QCOMPARE(stats.gpuPath, QStringLiteral("CPU"));
    }
    QVERIFY(stream.errorSpy.isEmpty());

    // Inactive: no frames, stats or state.
    stream.receiver->setActive(false);
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Stopped);
    QVERIFY(!stream.receiver->decoding());
    QVERIFY(!stream.receiver->stats().valid);
}

void FFmpegVideoReceiverStreamTest::_testLowLatencyTakesSwappedPackets()
{
    using StreamType = MockVideoStreamServer::StreamType;
    if (!MockVideoStreamServer::isStreamTypeAvailable(StreamType::RtpUdpH264)) {
        QSKIP("This GStreamer install lacks an H.264 encoder");
    }

    // Hold the first packet of each pair across readyRead signals so the test doesn't depend on UDP bursts.
    const quint16 port = reserveUdpPort(*this);
    constexpr int kSwapCount = 10;
    int swapsRemaining = 0;
    QByteArray held;
    QUdpSocket relay;
    QVERIFY(relay.bind(QHostAddress::LocalHost));
    // It loses none itself while the receiver's window opens.
    relay.setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, udpReceiveBufferSize());
    (void) connect(&relay, &QUdpSocket::readyRead, &relay, [&relay, &held, &swapsRemaining, port] {
        while (relay.hasPendingDatagrams()) {
            const QByteArray packet = relay.receiveDatagram().data();
            if ((swapsRemaining > 0) && held.isEmpty()) {
                held = packet;
                continue;
            }
            QCOMPARE(relay.writeDatagram(packet, QHostAddress::LocalHost, port), packet.size());
            if (!held.isEmpty()) {
                QCOMPARE(relay.writeDatagram(held, QHostAddress::LocalHost, port), held.size());
                held.clear();
                --swapsRemaining;
            }
        }
    });

    MockVideoStreamServer server;
    QVERIFY(server.start(StreamType::RtpUdpH264, QStringLiteral("127.0.0.1"), relay.localPort()));
    FFmpegReceiverUnderTest stream(QStringLiteral("udp://127.0.0.1:%1").arg(port));
    VideoReceiver::Config config = stream.receiver->config();
    config.lowLatency = true;
    stream.receiver->setConfig(config);
    sampleOften(*stream.receiver);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForDisplay());

    swapsRemaining = kSwapCount;
    QTRY_COMPARE_WITH_TIMEOUT(swapsRemaining, 0, TestTimeout::longMs());
    const auto lastSample = stream.receiver->stats().uptimeMs;
    QTRY_VERIFY_WITH_TIMEOUT(stream.receiver->stats().uptimeMs > lastSample, TestTimeout::mediumMs());
    QVERIFY(stream.receiver->stats().hasRtpStats());
    // Each swap would lose one. A busy machine may lose a packet of its own.
    const qint64 lost = stream.receiver->stats().packetsLost;
    QVERIFY2(lost < (kSwapCount / 4), qPrintable(QStringLiteral("%1 lost in %2 swaps").arg(lost).arg(kSwapCount)));
    QVERIFY(stream.errorSpy.isEmpty());
}

void FFmpegVideoReceiverStreamTest::_testStopWhileConnectingIsPrompt_data()
{
    QTest::addColumn<QString>("scheme");

    // A server that never answers, or a UDP stream that never delivers a complete frame.
    QTest::newRow("rtsp") << QStringLiteral("rtsp");
    QTest::newRow("mpeg-ts tcp") << QStringLiteral("tcp");
    QTest::newRow("rtp udp") << QStringLiteral("udp");
}

void FFmpegVideoReceiverStreamTest::_testStopWhileConnectingIsPrompt()
{
    QFETCH(QString, scheme);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QSignalSpy connected(&server, &QTcpServer::newConnection);
    const bool listens = (scheme == QStringLiteral("udp"));
    const quint16 udpPort = listens ? reserveUdpPort(*this) : 0;
    QVERIFY(!listens || udpPort != 0);
    const QString uri = listens ? QStringLiteral("udp://127.0.0.1:%1").arg(udpPort) : QStringLiteral("%1://127.0.0.1:%2/test").arg(scheme).arg(server.serverPort());

    // FFmpeg would wait this long for an answer by itself.
    FFmpegReceiverUnderTest stream(uri, false, std::chrono::seconds(30));
    sampleOften(*stream.receiver);
    stream.receiver->setActive(true);
    if (listens) {
        // Binding a probe can take the port from the receiver. Repeat the first fragment of one H.264 frame
        // until the session counts it. Without the rest of the frame it stays in Connecting.
        QUdpSocket sender;
        const QByteArray fragment = QByteArray::fromHex("8060 0001 00000000 00000001 7c85ff");
        QVERIFY(UnitTest::waitForCondition(
            [&] {
                const auto& session = stream.receiver->_session;
                if (!session) {
                    return false;
                }
                const auto rtp = session->counters().rtp;
                if (rtp && rtp->packetsReceived > 0) {
                    return true;
                }
                (void) sender.writeDatagram(fragment, QHostAddress::LocalHost, udpPort);
                return false;
            },
            TestTimeout::mediumDuration(), u"RTP fragment received"));
    } else {
        QVERIFY_SIGNAL_COUNT_WAIT(connected, 1, TestTimeout::mediumMs());
    }
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Connecting);

    QElapsedTimer stopping;
    stopping.start();
    stream.receiver->setActive(false);
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Stopped);
    // Stopping must interrupt the network wait before the connection timeout.
    QVERIFY(UnitTest::waitForCondition([&stream] { return _sessionsEnded(*stream.receiver); }, TestTimeout::shortDuration(), u"session ended"));
    QVERIFY2(stopping.elapsed() < TestTimeout::shortMs(), qPrintable(QString::number(stopping.elapsed())));
    QVERIFY(stream.errorSpy.isEmpty());
}

void FFmpegVideoReceiverStreamTest::_testRecordsStream_data()
{
    QTest::addColumn<int>("format");
    QTest::addColumn<bool>("withOutput");

    QTest::newRow("matroska") << int(VideoReceiver::FileFormat::Mkv) << true;
    QTest::newRow("mp4") << int(VideoReceiver::FileFormat::Mp4) << true;
    QTest::newRow("mov without an output") << int(VideoReceiver::FileFormat::Mov) << false;
}

void FFmpegVideoReceiverStreamTest::_testRecordsStream()
{
    QFETCH(int, format);
    QFETCH(bool, withOutput);

    using StreamType = MockVideoStreamServer::StreamType;
    if (!MockVideoStreamServer::isStreamTypeAvailable(StreamType::RtpUdpH264)) {
        QSKIP("This GStreamer install lacks an H.264 encoder");
    }

    MockVideoStreamServer server;
    QVERIFY(server.start(StreamType::RtpUdpH264, QStringLiteral("127.0.0.1"), reserveUdpPort(*this)));
    FFmpegReceiverUnderTest stream(server.servedUri());
    sampleOften(*stream.receiver);
    if (!withOutput) {
        stream.receiver->setVideoOutput(nullptr);
    }
    QSignalSpy startedSpy(stream.receiver.get(), &VideoReceiver::recordingStarted);
    QSignalSpy finishedSpy(stream.receiver.get(), &VideoReceiver::recordingFinished);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(VideoReceiver::State::Streaming));

    const auto fileFormat = static_cast<VideoReceiver::FileFormat>(format);
    const QString file = tempFilePath(QStringLiteral("stream.%1").arg(VideoReceiver::fileExtension(fileFormat)));
    stream.receiver->startRecording(file, fileFormat);
    QVERIFY(stream.receiver->recording());
    QTRY_COMPARE_WITH_TIMEOUT(startedSpy.count(), 1, TestTimeout::longMs());
    QCOMPARE(startedSpy.first().first().toString(), file);
    // Two seconds of the stream, as the statistics tell.
    QTRY_VERIFY_WITH_TIMEOUT((stream.receiver->stats().recordingMs > 2000) && (stream.receiver->stats().recordingBytes > 0), TestTimeout::longMs());
    const qint64 recordedMs = stream.receiver->stats().recordingMs;
    // What a crash now would leave: the video up to the last keyframe.
    const QString leftByCrash = tempFilePath(QStringLiteral("crash.%1").arg(VideoReceiver::fileExtension(fileFormat)));
    QVERIFY(QFile::copy(file, leftByCrash));
    QVERIFY(readRecording(leftByCrash).frames > 0);
    stream.receiver->stopRecording();
    QVERIFY(!stream.receiver->recording());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, TestTimeout::longMs());
    QCOMPARE(finishedSpy.first().at(0).toString(), file);
    QVERIFY2(finishedSpy.first().at(1).toString().isEmpty(), qPrintable(finishedSpy.first().at(1).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(stream.receiver->stats().recordingMs, qint64(-1), TestTimeout::mediumMs());

    // Finished as recordingFinished() said: the whole file reads, packets copied as they arrived.
    const RecordedVideo video = readRecording(file);
    QVERIFY(video.readable);
    QCOMPARE(video.codec, AV_CODEC_ID_H264);
    QCOMPARE(video.size, QSize(1280, 720));
    QVERIFY2(video.frames >= 30, qPrintable(QString::number(video.frames)));
    // The stream's times, from the first keyframe on: no more than the recording took, and its 30 frames a second.
    QVERIFY2((video.durationMs >= 1000) && (video.durationMs <= recordedMs + 2000), qPrintable(QStringLiteral("%1 ms of %2").arg(video.durationMs).arg(recordedMs)));
    QVERIFY2(qAbs((video.frames * 1000.0 / 30.0) - video.durationMs) < 500, qPrintable(QStringLiteral("%1 frames in %2 ms").arg(video.frames).arg(video.durationMs)));
    // MP4 and MOV in fragments, which a crash leaves readable.
    if (fileFormat != VideoReceiver::FileFormat::Mkv) {
        QFile recorded(file);
        QVERIFY(recorded.open(QIODevice::ReadOnly));
        QVERIFY(recorded.readAll().contains("moof"));
    }
    QVERIFY(stream.errorSpy.isEmpty());
}

void FFmpegVideoReceiverStreamTest::_testRecordingContinuesAfterReconnect()
{
    using StreamType = MockVideoStreamServer::StreamType;
    if (!MockVideoStreamServer::isStreamTypeAvailable(StreamType::RtpUdpH264)) {
        QSKIP("This GStreamer install lacks an H.264 encoder");
    }

    const quint16 port = reserveUdpPort(*this);
    MockVideoStreamServer server;
    QVERIFY(server.start(StreamType::RtpUdpH264, QStringLiteral("127.0.0.1"), port));
    FFmpegReceiverUnderTest stream(server.servedUri(), true, std::chrono::seconds(1));
    sampleOften(*stream.receiver);
    QSignalSpy startedSpy(stream.receiver.get(), &VideoReceiver::recordingStarted);
    QSignalSpy finishedSpy(stream.receiver.get(), &VideoReceiver::recordingFinished);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForDisplay());
    const QString file = tempFilePath(QStringLiteral("stream.mkv"));
    stream.receiver->startRecording(file, VideoReceiver::FileFormat::Mkv);
    QTRY_COMPARE_WITH_TIMEOUT(startedSpy.count(), 1, TestTimeout::longMs());

    // The stream is lost: its part finishes, and the recording goes on.
    server.stop();
    QVERIFY(stream.waitForState(VideoReceiver::State::Reconnecting));
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, TestTimeout::longMs());
    QCOMPARE(finishedSpy.first().at(0).toString(), file);
    QVERIFY(stream.receiver->recording());

    QVERIFY(server.start(StreamType::RtpUdpH264, QStringLiteral("127.0.0.1"), port));
    QTRY_COMPARE_WITH_TIMEOUT(startedSpy.count(), 2, TestTimeout::longMs());
    const QString secondPart = tempFilePath(QStringLiteral("stream_part2.mkv"));
    QCOMPARE(startedSpy.at(1).first().toString(), secondPart);
    stream.receiver->stopRecording();
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 2, TestTimeout::longMs());
    QCOMPARE(finishedSpy.at(1).at(0).toString(), secondPart);

    for (const QString& part : {file, secondPart}) {
        const RecordedVideo video = readRecording(part);
        QVERIFY2(video.readable && (video.frames > 0), qPrintable(part));
    }
    QVERIFY(stream.errorSpy.isEmpty());
}

void FFmpegVideoReceiverStreamTest::_testOutputSetAgainWaitsForKeyframe()
{
    // Longer than the receiver's timeout, and shorter than that with the first picture's 5 s.
    constexpr int kKeyframeWaitMs = 2500;

    const quint16 port = reserveUdpPort(*this);
    GstTest::FixtureRtpSender sender;
    QVERIFY2(sender.error().isEmpty(), qPrintable(sender.error()));
    FFmpegReceiverUnderTest stream(QStringLiteral("udp://127.0.0.1:%1").arg(port), true, std::chrono::seconds(1));
    sampleOften(*stream.receiver);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(VideoReceiver::State::Connecting));
    QVERIFY(sender.start(port));
    QVERIFY(stream.waitForDisplay());

    // Without an output the stream isn't decoded, so that with one again the picture starts at the next keyframe,
    // which a long GOP may send later than the timeout: the stream hasn't stalled for that.
    stream.receiver->setVideoOutput(nullptr);
    sender.holdKeyframes(true);
    const int framesSent = sender.frames();
    QVERIFY(UnitTest::waitForCondition([&sender, framesSent] { return sender.frames() >= (framesSent + 10); }, TestTimeout::mediumDuration(), u"frames sent without an output"));
    stream.stateSpy.clear();
    stream.receiver->setVideoOutput(stream.output.get());
    QVERIFY_NO_SIGNAL_WAIT(stream.stateSpy, kKeyframeWaitMs);
    QVERIFY(!stream.receiver->decoding());

    sender.holdKeyframes(false);
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::longMs());
    QCOMPARE(stream.receiver->stats().reconnects, 0);
    QVERIFY(stream.errorSpy.isEmpty());
}

UT_REGISTER_TEST(FFmpegVideoReceiverStreamTest)
