#include "VideoStreamResolverTest.h"

#include "VideoDecoderOptions.h"
#include "VideoSettings.h"
#include "VideoStreamResolver.h"
#include "VideoTestHelpers.h"

namespace {

using Role = VideoStreamResolver::Role;

constexpr int kNoStreamInfo = -1;
constexpr uint32_t kRtspTimeoutSec = 12;

VideoStreamResolver::Settings manualSettings(const QString& videoSource)
{
    VideoStreamResolver::Settings settings;
    settings.videoSource = videoSource;
    settings.udpUrl = QStringLiteral("0.0.0.0:5600");
    settings.tcpUrl = QStringLiteral("192.168.1.2:5000");
    settings.rtspUrl = QStringLiteral("rtsp://user:pass@cam.local:554/manual");
    settings.rtspTimeoutSec = kRtspTimeoutSec;
    return settings;
}

}  // namespace

void VideoStreamResolverTest::_testResolve_data()
{
    QTest::addColumn<QString>("videoSource");
    QTest::addColumn<QString>("address");  ///< Overrides the source's URL setting when not null
    QTest::addColumn<int>("streamType");
    QTest::addColumn<int>("encoding");
    QTest::addColumn<QString>("streamUri");
    QTest::addColumn<int>("role");
    QTest::addColumn<QString>("expectedUri");  ///< Empty: no stream
    QTest::addColumn<int>("expectedTimeoutSec");

    const QString udp264 = VideoSettings::videoSourceUDPH264;
    const QString rtsp = VideoSettings::videoSourceRTSP;
    const int primary = static_cast<int>(Role::Primary);
    const int thermal = static_cast<int>(Role::Thermal);
    const int tile = static_cast<int>(Role::Tile);
    const int h264 = VIDEO_STREAM_ENCODING_H264;
    const int h265 = VIDEO_STREAM_ENCODING_H265;
    const int timeout = 3;
    const int rtspTimeout = kRtspTimeoutSec;

    // clang-format off
    QTest::newRow("disabled") << QString(VideoSettings::videoDisabled) << QString() << kNoStreamInfo << h264 << QString() << primary << QString() << 0;
    QTest::newRow("UVC camera") << QStringLiteral("Integrated Camera") << QString() << kNoStreamInfo << h264 << QString() << primary << QString() << 0;
    QTest::newRow("UDP h.264") << udp264 << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("udp://0.0.0.0:5600") << timeout;
    QTest::newRow("UDP h.264 without address") << udp264 << QStringLiteral("") << kNoStreamInfo << h264 << QString() << primary << QString() << 0;
    QTest::newRow("UDP h.265") << QString(VideoSettings::videoSourceUDPH265) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("udp265://0.0.0.0:5600") << timeout;
    QTest::newRow("MPEG-TS") << QString(VideoSettings::videoSourceMPEGTS) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("mpegts://0.0.0.0:5600") << timeout;
    QTest::newRow("RTSP") << rtsp << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("rtsp://user:pass@cam.local:554/manual") << rtspTimeout;
    QTest::newRow("RTSP without URL") << rtsp << QStringLiteral("") << kNoStreamInfo << h264 << QString() << primary << QString() << 0;
    QTest::newRow("TCP") << QString(VideoSettings::videoSourceTCP) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("tcp://192.168.1.2:5000") << timeout;
    QTest::newRow("3DR Solo") << QString(VideoSettings::videoSource3DRSolo) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("udp://0.0.0.0:5600") << timeout;
    QTest::newRow("Parrot Discovery") << QString(VideoSettings::videoSourceParrotDiscovery) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("udp://0.0.0.0:8888") << timeout;
    QTest::newRow("Yuneec Mantis G") << QString(VideoSettings::videoSourceYuneecMantisG) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("rtsp://192.168.42.1:554/live") << rtspTimeout;
    QTest::newRow("Herelink AirUnit") << QString(VideoSettings::videoSourceHerelinkAirUnit) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("rtsp://192.168.0.10:8554/H264Video") << rtspTimeout;
    QTest::newRow("Herelink Hotspot") << QString(VideoSettings::videoSourceHerelinkHotspot) << QString() << kNoStreamInfo << h264 << QString() << primary << QStringLiteral("rtsp://192.168.43.1:8554/fpv_stream") << rtspTimeout;
    QTest::newRow("thermal ignores the manual source") << rtsp << QString() << kNoStreamInfo << h264 << QString() << thermal << QString() << 0;
    QTest::newRow("tile ignores the manual source") << rtsp << QString() << kNoStreamInfo << h264 << QString() << tile << QString() << 0;

    // A camera-advertised stream wins over the manual source, including a manual UDP address.
    QTest::newRow("auto RTSP over manual UDP") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTSP) << h264 << QStringLiteral("rtsp://10.0.0.1/main") << primary << QStringLiteral("rtsp://10.0.0.1/main") << rtspTimeout;
    QTest::newRow("auto UDP port over manual UDP") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h264 << QStringLiteral("5601") << primary << QStringLiteral("udp://0.0.0.0:5601") << timeout;
    QTest::newRow("auto UDP h.265 port") << QString(VideoSettings::videoDisabled) << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h265 << QStringLiteral("5602") << primary << QStringLiteral("udp265://0.0.0.0:5602") << timeout;
    QTest::newRow("auto UDP URI") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h264 << QStringLiteral("udp://1.2.3.4:5600") << primary << QStringLiteral("udp://1.2.3.4:5600") << timeout;
    // A camera names any UDP stream udp://: the stream's type and encoding pick QGC's scheme.
    QTest::newRow("auto UDP h.265 URI") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h265 << QStringLiteral("udp://1.2.3.4:5602") << primary << QStringLiteral("udp265://1.2.3.4:5602") << timeout;
    QTest::newRow("auto MPEG-TS URI") << udp264 << QString() << int(VIDEO_STREAM_TYPE_MPEG_TS) << h264 << QStringLiteral("udp://1.2.3.4:5603") << primary << QStringLiteral("mpegts://1.2.3.4:5603") << timeout;
    QTest::newRow("auto UDP h.265 URI in QGC's scheme") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h265 << QStringLiteral("udp265://1.2.3.4:5602") << primary << QStringLiteral("udp265://1.2.3.4:5602") << timeout;
    // mavlink-camera-manager sends no encoding and names an H.265 stream udp265://; the encoding wins when it is sent.
    QTest::newRow("auto UDP h.265 URI in QGC's scheme, no encoding") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << int(VIDEO_STREAM_ENCODING_UNKNOWN) << QStringLiteral("udp265://1.2.3.4:5602") << primary << QStringLiteral("udp265://1.2.3.4:5602") << timeout;
    QTest::newRow("auto UDP URI, no encoding") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << int(VIDEO_STREAM_ENCODING_UNKNOWN) << QStringLiteral("udp://1.2.3.4:5600") << primary << QStringLiteral("udp://1.2.3.4:5600") << timeout;
    QTest::newRow("auto UDP h.264 URI named udp265") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h264 << QStringLiteral("udp265://1.2.3.4:5600") << primary << QStringLiteral("udp://1.2.3.4:5600") << timeout;
    QTest::newRow("auto UDP URI without host") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h264 << QStringLiteral("udp://:5604") << primary << QStringLiteral("udp://0.0.0.0:5604") << timeout;
    // Neither a port nor a UDP URI: left as it is, which no receiver plays, rather than made into another address.
    QTest::newRow("auto UDP port out of range") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h264 << QStringLiteral("70000") << primary << QStringLiteral("70000") << timeout;
    QTest::newRow("auto UDP h.265 address without scheme") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h265 << QStringLiteral("1.2.3.4:5602") << primary << QStringLiteral("1.2.3.4:5602") << timeout;
    QTest::newRow("auto MPEG-TS port") << udp264 << QString() << int(VIDEO_STREAM_TYPE_MPEG_TS) << h264 << QStringLiteral("5603") << primary << QStringLiteral("mpegts://0.0.0.0:5603") << timeout;
    QTest::newRow("auto TCP over manual TCP") << QString(VideoSettings::videoSourceTCP) << QString() << int(VIDEO_STREAM_TYPE_TCP_MPEG) << h264 << QStringLiteral("tcp://10.0.0.1:5000") << primary << QStringLiteral("tcp://10.0.0.1:5000") << timeout;
    QTest::newRow("auto without URI falls back to manual") << udp264 << QString() << int(VIDEO_STREAM_TYPE_RTSP) << h264 << QString() << primary << QStringLiteral("udp://0.0.0.0:5600") << timeout;
    QTest::newRow("auto thermal RTSP") << rtsp << QString() << int(VIDEO_STREAM_TYPE_RTSP) << h264 << QStringLiteral("rtsp://10.0.0.1/thermal") << thermal << QStringLiteral("rtsp://10.0.0.1/thermal") << rtspTimeout;
    QTest::newRow("auto thermal UDP port") << rtsp << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h264 << QStringLiteral("5610") << thermal << QStringLiteral("udp://0.0.0.0:5610") << timeout;
    QTest::newRow("auto thermal without URI") << rtsp << QString() << int(VIDEO_STREAM_TYPE_RTSP) << h264 << QString() << thermal << QString() << 0;
    QTest::newRow("auto tile RTSP") << rtsp << QString() << int(VIDEO_STREAM_TYPE_RTSP) << h264 << QStringLiteral("rtsp://10.0.0.1/wide") << tile << QStringLiteral("rtsp://10.0.0.1/wide") << rtspTimeout;
    QTest::newRow("auto tile UDP h.265 port") << rtsp << QString() << int(VIDEO_STREAM_TYPE_RTPUDP) << h265 << QStringLiteral("5611") << tile << QStringLiteral("udp265://0.0.0.0:5611") << timeout;
    // clang-format on
}

void VideoStreamResolverTest::_testResolve()
{
    QFETCH(QString, videoSource);
    QFETCH(QString, address);
    QFETCH(int, streamType);
    QFETCH(int, encoding);
    QFETCH(QString, streamUri);
    QFETCH(int, role);
    QFETCH(QString, expectedUri);
    QFETCH(int, expectedTimeoutSec);

    VideoStreamResolver::Settings settings = manualSettings(videoSource);
    if (!address.isNull()) {
        settings.udpUrl = address;
        settings.tcpUrl = address;
        settings.rtspUrl = address;
    }

    std::unique_ptr<QGCVideoStreamInfo> streamInfo;
    if (streamType != kNoStreamInfo) {
        streamInfo = VideoTestHelpers::makeStreamInfo(static_cast<VIDEO_STREAM_TYPE>(streamType), streamUri.toUtf8().constData(), static_cast<VIDEO_STREAM_ENCODING>(encoding));
    }

    const std::optional<VideoReceiver::Config> config = VideoStreamResolver::resolve(settings, streamInfo.get(), static_cast<Role>(role));
    if (expectedUri.isEmpty()) {
        QVERIFY(!config.has_value());
        return;
    }
    QVERIFY(config.has_value());
    QCOMPARE(config->uri, expectedUri);
    QCOMPARE(config->timeout.count(), expectedTimeoutSec);
}

void VideoStreamResolverTest::_testStreamSettingsPassThrough()
{
    VideoStreamResolver::Settings settings = manualSettings(VideoSettings::videoSourceUDPH264);
    settings.lowLatency = true;
    settings.rtpJitterLatencyMs = 250;
    settings.softwareDecoderThreads = 3;
    settings.autoReconnect = false;
    settings.audio = true;
    // For rtsps:// streams only, which none of these is.
    settings.acceptSelfSignedCertificates = true;
    const auto streamInfo = VideoTestHelpers::makeStreamInfo(VIDEO_STREAM_TYPE_RTSP, "rtsp://10.0.0.1/thermal");

    for (const auto& [info, role] :
         {std::pair{static_cast<QGCVideoStreamInfo*>(nullptr), Role::Primary}, std::pair{streamInfo.get(), Role::Thermal}, std::pair{streamInfo.get(), Role::Tile}}) {
        const std::optional<VideoReceiver::Config> config = VideoStreamResolver::resolve(settings, info, role);
        QVERIFY(config.has_value());
        QVERIFY(config->lowLatency);
        QCOMPARE(config->rtpJitterLatencyMs, 250);
        QCOMPARE(config->softwareDecoderThreads, 3);
        QVERIFY(!config->autoReconnect);
        QVERIFY(!config->acceptSelfSignedCertificate);
        // One stream is heard at a time: the main one.
        QCOMPARE(config->audio, role == Role::Primary);
    }
}

void VideoStreamResolverTest::_testTrustedCertificate_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("expected");

    QTest::newRow("default port") << QStringLiteral("rtsps://user:pass@cam.local/main") << QStringLiteral("0a");
    QTest::newRow("same port given") << QStringLiteral("rtsps://CAM.local:322/other") << QStringLiteral("0a");
    QTest::newRow("another port") << QStringLiteral("rtsps://cam.local:8322/main") << QStringLiteral("0b");
    QTest::newRow("IPv6 address") << QStringLiteral("rtsps://[fd00::1]/main") << QStringLiteral("0c");
    QTest::newRow("host whose name ends another's") << QStringLiteral("rtsps://local/main") << QString();
}

void VideoStreamResolverTest::_testTrustedCertificate()
{
    QFETCH(QString, url);
    QFETCH(QString, expected);

    VideoStreamResolver::Settings settings = manualSettings(VideoSettings::videoSourceRTSP);
    settings.rtspUrl = url;
    settings.trustedCertificates = QStringLiteral("cam.local:322|0a cam.local:8322|0b [fd00::1]:322|0c");
    std::optional<VideoReceiver::Config> config = VideoStreamResolver::resolve(settings, nullptr, Role::Primary);
    QVERIFY(config.has_value());
    QVERIFY(!config->acceptSelfSignedCertificate);
    QVERIFY(config->trustedCertificate.isEmpty());

    settings.acceptSelfSignedCertificates = true;
    config = VideoStreamResolver::resolve(settings, nullptr, Role::Primary);
    QVERIFY(config.has_value());
    QVERIFY(config->acceptSelfSignedCertificate);
    QCOMPARE(config->trustedCertificate, expected);
}

void VideoStreamResolverTest::_testDisplayConfig_data()
{
    QTest::addColumn<bool>("forceCpuVideoPath");
    QTest::addColumn<int>("forceVideoDecoder");
    QTest::addColumn<bool>("gpuZeroCopy");

    QTest::newRow("default") << false << int(VideoDecoderOption::Default) << true;
    QTest::newRow("hardware decoder") << false << int(VideoDecoderOption::Hardware) << true;
    QTest::newRow("CPU path forced") << true << int(VideoDecoderOption::Default) << false;
    QTest::newRow("software decoder forced") << false << int(VideoDecoderOption::Software) << false;
}

void VideoStreamResolverTest::_testDisplayConfig()
{
    QFETCH(bool, forceCpuVideoPath);
    QFETCH(int, forceVideoDecoder);
    QFETCH(bool, gpuZeroCopy);

    VideoStreamResolver::Settings settings = manualSettings(VideoSettings::videoSourceRTSP);
    settings.conversionElement = QByteArrayLiteral("videoconvert");
    settings.forceCpuVideoPath = forceCpuVideoPath;
    settings.forceVideoDecoder = static_cast<VideoDecoderOption>(forceVideoDecoder);

    const VideoReceiver::DisplayConfig display = VideoStreamResolver::displayConfig(settings, nullptr, Role::Primary);
    QCOMPARE(display.conversionElement, QByteArrayLiteral("videoconvert"));
    QVERIFY(!display.disablePixelAspectRatio);
    QCOMPARE(display.gpuZeroCopy, gpuZeroCopy);
}

void VideoStreamResolverTest::_testForcedAspectRatio_data()
{
    QTest::addColumn<int>("role");
    QTest::addColumn<bool>("advertised");
    QTest::addColumn<bool>("forced");

    QTest::newRow("configured stream") << int(Role::Primary) << false << true;
    // A camera says what its streams are, the one it has for the main picture too.
    QTest::newRow("camera's main stream") << int(Role::Primary) << true << false;
    QTest::newRow("thermal stream") << int(Role::Thermal) << true << false;
    QTest::newRow("stream in a tile") << int(Role::Tile) << true << false;
    QTest::newRow("USB camera") << int(Role::Camera) << false << false;
}

void VideoStreamResolverTest::_testForcedAspectRatio()
{
    QFETCH(int, role);
    QFETCH(bool, advertised);
    QFETCH(bool, forced);

    VideoStreamResolver::Settings settings = manualSettings(VideoSettings::videoSourceRTSP);
    settings.forcedAspectRatio = 4.0 / 3.0;
    const auto streamInfo = VideoTestHelpers::makeStreamInfo(VIDEO_STREAM_TYPE_RTSP, "rtsp://10.0.0.1/main");
    const QGCVideoStreamInfo* const info = advertised ? streamInfo.get() : nullptr;

    QCOMPARE(VideoStreamResolver::forcedAspectRatio(settings, info, static_cast<Role>(role)), forced ? (4.0 / 3.0) : 0.0);
    // A picture that is stretched anyway isn't scaled to square pixels first.
    QCOMPARE(VideoStreamResolver::displayConfig(settings, info, static_cast<Role>(role)).disablePixelAspectRatio, forced);
}

void VideoStreamResolverTest::_testRotation_data()
{
    QTest::addColumn<int>("role");
    QTest::addColumn<bool>("advertised");
    QTest::addColumn<bool>("rotated");

    QTest::newRow("configured stream") << int(Role::Primary) << false << true;
    // A camera's streams turn as it reports, the one it has for the main picture too.
    QTest::newRow("camera's main stream") << int(Role::Primary) << true << false;
    QTest::newRow("thermal stream") << int(Role::Thermal) << true << false;
    QTest::newRow("stream in a tile") << int(Role::Tile) << true << false;
    // The USB camera has its own rotation setting.
    QTest::newRow("USB camera") << int(Role::Camera) << false << false;
}

void VideoStreamResolverTest::_testRotation()
{
    QFETCH(int, role);
    QFETCH(bool, advertised);
    QFETCH(bool, rotated);

    VideoStreamResolver::Settings settings = manualSettings(VideoSettings::videoSourceRTSP);
    settings.rotation = 90;
    const auto streamInfo = VideoTestHelpers::makeStreamInfo(VIDEO_STREAM_TYPE_RTSP, "rtsp://10.0.0.1/main");
    const QGCVideoStreamInfo* const info = advertised ? streamInfo.get() : nullptr;

    QCOMPARE(VideoStreamResolver::rotation(settings, info, static_cast<Role>(role)), rotated ? 90 : 0);
    // A forced ratio is that of the picture before it is turned.
    settings.forcedAspectRatio = 4.0 / 3.0;
    QCOMPARE(VideoStreamResolver::forcedAspectRatio(settings, info, static_cast<Role>(role)), rotated ? (3.0 / 4.0) : 0.0);
    settings.rotation = 180;
    QCOMPARE(VideoStreamResolver::forcedAspectRatio(settings, info, static_cast<Role>(role)), rotated ? (4.0 / 3.0) : 0.0);
}

void VideoStreamResolverTest::_testNetworkSources_data()
{
    QTest::addColumn<QString>("videoSource");
    QTest::addColumn<bool>("networkSource");

    QTest::newRow("disabled") << QString(VideoSettings::videoDisabled) << false;
    QTest::newRow("UVC camera") << QStringLiteral("Integrated Camera") << false;
    QTest::newRow("RTSP") << QString(VideoSettings::videoSourceRTSP) << true;
    QTest::newRow("Herelink Hotspot") << QString(VideoSettings::videoSourceHerelinkHotspot) << true;
}

void VideoStreamResolverTest::_testNetworkSources()
{
    QFETCH(QString, videoSource);
    QFETCH(bool, networkSource);

    QCOMPARE(VideoStreamResolver::isNetworkSource(videoSource), networkSource);
}

UT_REGISTER_TEST_LIGHTWEIGHT(VideoStreamResolverTest)
