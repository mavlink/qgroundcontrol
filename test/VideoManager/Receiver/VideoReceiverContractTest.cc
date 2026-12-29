#include "VideoReceiverContractTest.h"

#include <chrono>
#include <memory>
#include <utility>

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QtEndian>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoSink>
#include <QtMultimediaQuick/private/qquickvideooutput_p.h>
#include <QtNetwork/QSslCertificate>
#include <QtNetwork/QSslConfiguration>
#include <QtNetwork/QSslKey>
#include <QtNetwork/QSslServer>
#include <QtNetwork/QSslSocket>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QUdpSocket>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>

#include "GStreamerTestHelpers.h"
#include "GstReceiverTimings.h"
#include "GstVideoReceiver.h"
#include "NTRIP/Support/NTRIPTlsTestFixtures.h"
#include "QtMultimedia/QtMultimediaReceiverTestSupport.h"
#include "QtMultimedia/QtMultimediaVideoReceiverTest.h"
#include "QtMultimediaVideoReceiver.h"
#include "VideoReceiver.h"
#include "VideoStreamStats.h"
#include "VideoTestHelpers.h"

#ifdef QGC_FFMPEG_VIDEO
#include "FFmpeg/FFmpegVideoReceiverStreamTest.h"
#include "FFmpegVideoReceiver.h"
#endif

namespace {

enum class ContractBackend
{
    GStreamer,
    QtMultimedia,
#ifdef QGC_FFMPEG_VIDEO
    FFmpeg,
#endif
};

// The stream GstTest::FixtureRtpSender sends.
constexpr QSize kContractFrameSize{320, 240};
// The shortest stream timeout, so that a lost stream is noticed in about a second.
constexpr std::chrono::seconds kContractTimeout{1};
// A window that shows a reconnect would have started: the first one follows a failure after a second.
constexpr int kContractNoReconnectWindowMs = 1200;

QList<std::pair<const char*, ContractBackend>> contractBackends()
{
    return {
        {"GStreamer", ContractBackend::GStreamer},
        {"Qt Multimedia", ContractBackend::QtMultimedia},
#ifdef QGC_FFMPEG_VIDEO
        {"FFmpeg", ContractBackend::FFmpeg},
#endif
    };
}

void addBackendRows()
{
    QTest::addColumn<int>("backend");

    for (const auto& [name, backend] : contractBackends()) {
        QTest::newRow(name) << int(backend);
    }
}

std::unique_ptr<VideoReceiver> createContractReceiver(ContractBackend backend)
{
    if (backend == ContractBackend::QtMultimedia) {
        auto receiver = std::make_unique<QtMultimediaVideoReceiver>();
        QtMultimediaVideoReceiverTest::sampleOften(*receiver);
        return receiver;
    }
#ifdef QGC_FFMPEG_VIDEO
    if (backend == ContractBackend::FFmpeg) {
        auto receiver = std::make_unique<FFmpegVideoReceiver>();
        FFmpegVideoReceiverStreamTest::sampleOften(*receiver);
        return receiver;
    }
#endif
    // Looks at its stream ten times a second rather than once: the cases wait for its statistics, and for it to
    // notice a stream that stopped.
    auto receiver = std::make_unique<GstVideoReceiver>(nullptr, GstReceiverTimings{.watchdogInterval = std::chrono::milliseconds(100)});
    // The CPU display path needs no GPU on the test host.
    receiver->setDisplayConfig({.conversionElement = {}, .disablePixelAspectRatio = false, .gpuZeroCopy = false});
    return receiver;
}

/// Longer than a receiver that gave up on a port nobody sends to would take to say so. GStreamer: the timeout, counted
/// from the worker's first look at the stream and checked at the first one after it is over. Qt Multimedia: the
/// timeout and the five seconds FFmpeg has for a stream's first frame, after which its player gives up and the
/// receiver listens again. FFmpeg: two timeouts and a half, as its watchdog would fail a silent session after one.
int silentPortWindowMs(ContractBackend backend)
{
    switch (backend) {
    case ContractBackend::QtMultimedia:
        return 6500;
#ifdef QGC_FFMPEG_VIDEO
    case ContractBackend::FFmpeg:
        return 2500;
#endif
    case ContractBackend::GStreamer:
        break;
    }
    return 1500;
}

/// A receiver of one backend that listens on a free UDP port of loopback, with spies on its signals, a VideoOutput in
/// a shown window, and a sender of the test stream.
struct ContractStream : VideoTestHelpers::SpiedReceiver<>
{
    ContractStream(ContractBackend backend, bool autoReconnect, const QString& resource = QString::fromLatin1(GstTest::kH264Stream))
        : SpiedReceiver(createContractReceiver(backend))
        , output(new QQuickVideoOutput(window.contentItem()))
        , port(VideoTestHelpers::freeUdpPort())
        , sender(resource)
    {
        window.resize(kContractFrameSize);
        output->setSize(QSizeF(kContractFrameSize));
        window.show();
        receiver->setConfig({.uri = QStringLiteral("udp://127.0.0.1:%1").arg(port), .timeout = kContractTimeout, .lowLatency = true, .autoReconnect = autoReconnect});
        receiver->setVideoOutput(output);
    }

    ~ContractStream() { receiver.reset(); }

    /// The receiver has been in @p state since the spy was cleared.
    bool passedThrough(VideoReceiver::State state) const { return stateSpy.contains(QVariantList{QVariant::fromValue(state)}); }

    /// Frames of the stream reach the output and the statistics measure them.
    [[nodiscard]] bool waitForDisplay() const { return SpiedReceiver::waitForDisplay(kContractFrameSize); }

    /// Sends the stream to the receiver once it listens, until it is displayed.
    [[nodiscard]] bool sendUntilDisplayed() { return waitForState(VideoReceiver::State::Connecting) && sender.start(port) && waitForDisplay(); }

    [[nodiscard]] bool startStreaming()
    {
        receiver->setActive(true);
        return sendUntilDisplayed();
    }

    QQuickWindow window;
    QQuickVideoOutput* const output;
    const quint16 port;
    GstTest::FixtureRtpSender sender;
};

/// An RTSP server on loopback that sends the test stream inside the RTSP connection.
class RtspServer
{
public:
    RtspServer()
        : RtspServer(std::make_unique<QTcpServer>())
    {}

    /// Refuses connections from now on.
    void close() { _server->close(); }

    [[nodiscard]] bool listen() { return _server->listen(QHostAddress::LocalHost) && _rtp.bind(QHostAddress::LocalHost); }

    /// Sends no more of the stream, over a connection that stays.
    void fallSilent() { _sender.stop(); }

    QString endpoint() const { return QStringLiteral("localhost:%1").arg(_server->serverPort()); }

    /// "rtspt": the client asks for the one transport the server has.
    QString uri() const { return QStringLiteral("rtspt://%1/test").arg(endpoint()); }

protected:
    explicit RtspServer(std::unique_ptr<QTcpServer> server)
        : _server(std::move(server))
    {
        (void) QObject::connect(_server.get(), &QTcpServer::pendingConnectionAvailable, _server.get(), [this] { _serve(_server->nextPendingConnection()); });
        (void) QObject::connect(&_rtp, &QUdpSocket::readyRead, &_rtp, [this] { _forwardRtp(); });
    }

    const std::unique_ptr<QTcpServer> _server;

private:
    void _serve(QTcpSocket* client)
    {
        _client = client;
        _received.clear();
        _sender.stop();
        (void) QObject::connect(client, &QTcpSocket::readyRead, client, [this, client] {
            if (client == _client) {
                _received += client->readAll();
                while (_takeMessage()) {
                }
            }
        });
        (void) QObject::connect(client, &QTcpSocket::disconnected, client, &QObject::deleteLater);
    }

    /// Takes the client's next request, which it answers, or RTCP packet.
    bool _takeMessage()
    {
        if (_received.startsWith('$')) {
            const qsizetype size = (_received.size() < 4) ? 4 : (4 + qFromBigEndian<quint16>(_received.constData() + 2));
            if (_received.size() < size) {
                return false;
            }
            _received.remove(0, size);
            return true;
        }
        const qsizetype end = _received.indexOf("\r\n\r\n");
        if (end < 0) {
            return false;
        }
        const QString request = QString::fromLatin1(_received.first(end));
        _received.remove(0, end + 4);
        _answer(request);
        return true;
    }

    void _answer(const QString& request)
    {
        static const QRegularExpression sequence(QStringLiteral("CSeq: *(\\d+)"), QRegularExpression::CaseInsensitiveOption);
        QByteArray status = "200 OK";
        QByteArray headers = "Session: 1\r\n";
        QByteArray body;
        if (request.startsWith(QLatin1String("OPTIONS"))) {
            headers = "Public: DESCRIBE, SETUP, PLAY, TEARDOWN\r\n";
        } else if (request.startsWith(QLatin1String("DESCRIBE"))) {
            body =
                "v=0\r\no=- 1 1 IN IP4 127.0.0.1\r\ns=test\r\nc=IN IP4 0.0.0.0\r\nt=0 0\r\n"
                "m=video 0 RTP/AVP 96\r\na=rtpmap:96 H264/90000\r\na=control:video\r\n";
            headers = "Content-Type: application/sdp\r\n";
        } else if (request.startsWith(QLatin1String("SETUP"))) {
            if (request.contains(QLatin1String("RTP/AVP/TCP"))) {
                headers += "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n";
            } else {
                status = "461 Unsupported Transport";
            }
        }
        _client->write("RTSP/1.0 " + status + "\r\nCSeq: " + sequence.match(request).captured(1).toLatin1() + "\r\n" + headers +
                       "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        if (request.startsWith(QLatin1String("PLAY"))) {
            (void) _sender.start(_rtp.localPort());
        }
    }

    void _forwardRtp()
    {
        while (_rtp.hasPendingDatagrams()) {
            QByteArray packet(4 + _rtp.pendingDatagramSize(), Qt::Uninitialized);
            const qint64 size = _rtp.readDatagram(packet.data() + 4, packet.size() - 4);
            packet[0] = '$';
            packet[1] = 0;
            qToBigEndian(static_cast<quint16>(size), packet.data() + 2);
            if (_client && (_client->state() == QAbstractSocket::ConnectedState)) {
                _client->write(packet);
            }
        }
    }

    QUdpSocket _rtp;
    QPointer<QTcpSocket> _client;
    QByteArray _received;
    GstTest::FixtureRtpSender _sender;
};

/// The same over TLS. Every certificate of NTRIPTlsTestFixtures.h is for its key.
class TlsRtspServer : public RtspServer
{
public:
    explicit TlsRtspServer(const QByteArray& certificatePem)
        : RtspServer(std::make_unique<QSslServer>())
    {
        setCertificate(certificatePem);
        (void) QObject::connect(_sslServer(), &QSslServer::startedEncryptionHandshake, _sslServer(), [this] { ++_connections; });
    }

    /// Made so far, those that ended with the certificate too.
    int connections() const { return _connections; }

    /// For the connections from now on.
    void setCertificate(const QByteArray& pem)
    {
        QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
        tls.setLocalCertificate(QSslCertificate(pem, QSsl::Pem));
        tls.setPrivateKey(QSslKey(GPSTest::PRIVATE_KEY_PEM, QSsl::Rsa, QSsl::Pem));
        _sslServer()->setSslConfiguration(tls);
    }

    QString uri() const { return QStringLiteral("rtsps://%1/test").arg(endpoint()); }

private:
    QSslServer* _sslServer() const { return static_cast<QSslServer*>(_server.get()); }

    int _connections = 0;
};

}  // namespace

void VideoReceiverContractTest::_ignoreBackendLogs()
{
    QFETCH(int, backend);
    if (static_cast<ContractBackend>(backend) != ContractBackend::QtMultimedia) {
        return;
    }
    for (const QtMultimediaTest::IgnoredLog& log : QtMultimediaTest::playerLogs()) {
        ignoreLogMessage(log.category, log.type, log.pattern);
    }
    for (const QtMultimediaTest::IgnoredLog& log : QtMultimediaTest::encoderFallbackLogs()) {
        ignoreLogMessage(log.category, log.type, log.pattern);
    }
}

void VideoReceiverContractTest::_testListensUntilStreamStarts_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testListensUntilStreamStarts()
{
    QFETCH(int, backend);
    const auto contractBackend = static_cast<ContractBackend>(backend);
    _ignoreBackendLogs();

    // Without auto-reconnect a stream that fails stops, so one that stays Connecting didn't fail.
    ContractStream stream(contractBackend, /*autoReconnect=*/false);
    QVERIFY(stream.port != 0);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(VideoReceiver::State::Connecting));
    stream.stateSpy.clear();
    QVERIFY_NO_SIGNAL_WAIT(stream.stateSpy, silentPortWindowMs(contractBackend));
    QVERIFY(stream.errorSpy.isEmpty());

    QVERIFY(stream.sendUntilDisplayed());
    QVERIFY(stream.errorSpy.isEmpty());
}

void VideoReceiverContractTest::_testIncompleteAddressStops_data()
{
    QTest::addColumn<int>("backend");
    QTest::addColumn<QString>("uri");

    QTest::newRow("GStreamer, TCP without a port") << int(ContractBackend::GStreamer) << QStringLiteral("tcp://127.0.0.1");
    QTest::newRow("GStreamer, UDP without a port") << int(ContractBackend::GStreamer) << QStringLiteral("mpegts://127.0.0.1");
    QTest::newRow("Qt Multimedia, TCP without a port") << int(ContractBackend::QtMultimedia) << QStringLiteral("tcp://127.0.0.1");
    QTest::newRow("Qt Multimedia, UDP without a port") << int(ContractBackend::QtMultimedia) << QStringLiteral("mpegts://127.0.0.1");
#ifdef QGC_FFMPEG_VIDEO
    QTest::newRow("FFmpeg, TCP without a port") << int(ContractBackend::FFmpeg) << QStringLiteral("tcp://127.0.0.1");
    QTest::newRow("FFmpeg, UDP without a port") << int(ContractBackend::FFmpeg) << QStringLiteral("mpegts://127.0.0.1");
#endif
}

void VideoReceiverContractTest::_testIncompleteAddressStops()
{
    QFETCH(int, backend);
    QFETCH(QString, uri);
    const auto contractBackend = static_cast<ContractBackend>(backend);
    _ignoreBackendLogs();

    ContractStream stream(contractBackend, /*autoReconnect=*/true);
    VideoReceiver::Config config = stream.receiver->config();
    config.uri = uri;
    stream.receiver->setConfig(config);

    const bool gstreamer = (contractBackend == ContractBackend::GStreamer);
    if (gstreamer) {
        expectLogMessage("Video.GStreamer.GstSourceFactory", QtWarningMsg, QRegularExpression(QStringLiteral("^Invalid port in")));
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
#ifdef QGC_FFMPEG_VIDEO
    } else if (contractBackend == ContractBackend::FFmpeg) {
        expectLogMessage("Video.FFmpegVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("can't play")));
#endif
    } else {
        expectLogMessage("Video.QtMultimediaVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("can't play")));
    }
    stream.receiver->setActive(true);

    // Connecting again can't complete the address: the receiver stops at once, though it reconnects after a failure.
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    if (gstreamer) {
        verifyExpectedLogMessage();
    }
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Stopped);
    QVERIFY(!stream.passedThrough(VideoReceiver::State::Reconnecting));

    // A stream that doesn't run takes no recording.
    stream.receiver->startRecording(tempFilePath(QStringLiteral("stream.mkv")), VideoReceiver::FileFormat::Mkv);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 2, TestTimeout::mediumMs());
    QVERIFY(!stream.receiver->recording());
    QVERIFY(QDir(tempDirPath()).isEmpty());
}

void VideoReceiverContractTest::_testUntrustedCertificateStops_data()
{
    using StreamCertificateTrust::Verdict;

    QTest::addColumn<int>("backend");
    QTest::addColumn<QByteArray>("certificate");
    QTest::addColumn<bool>("acceptSelfSigned");
    QTest::addColumn<int>("verdict");

    const std::pair<const char*, ContractBackend> backends[] = {
        {"GStreamer", ContractBackend::GStreamer},
#ifdef QGC_FFMPEG_VIDEO
        {"FFmpeg", ContractBackend::FFmpeg},
#endif
    };
    for (const auto& [name, backend] : backends) {
        QTest::addRow("%s, self-signed", name) << int(backend) << GPSTest::SERVER_CERT_PEM << false << int(Verdict::NotOptedIn);
        QTest::addRow("%s, of an unknown issuer", name) << int(backend) << GPSTest::ISSUED_CERT_PEM << true << int(Verdict::NotTrusted);
    }
    // Its player takes no certificate, so the user isn't sent to the setting.
    QTest::newRow("Qt Multimedia, self-signed") << int(ContractBackend::QtMultimedia) << GPSTest::SERVER_CERT_PEM << true << int(Verdict::NotTrusted);
}

void VideoReceiverContractTest::_testUntrustedCertificateStops()
{
    QFETCH(int, backend);
    QFETCH(QByteArray, certificate);
    QFETCH(bool, acceptSelfSigned);
    QFETCH(int, verdict);
    const auto contractBackend = static_cast<ContractBackend>(backend);
    if (!QSslSocket::supportsSsl()) {
        QSKIP("No TLS backend available");
    }
    _ignoreBackendLogs();

    TlsRtspServer server(certificate);
    QVERIFY(server.listen());
    ContractStream stream(contractBackend, /*autoReconnect=*/true);
    VideoReceiver::Config config = stream.receiver->config();
    config.uri = server.uri();
    config.timeout = std::chrono::seconds(5);
    config.acceptSelfSignedCertificate = acceptSelfSigned;
    stream.receiver->setConfig(config);

    const bool gstreamer = (contractBackend == ContractBackend::GStreamer);
    if (gstreamer) {
        GSTTEST_SKIP_UNLESS_FACTORIES("rtspsrc");
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^GStreamer error from ")));
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    } else if (contractBackend == ContractBackend::QtMultimedia) {
        ignoreLogMessage("qt.multimedia.ffmpeg.mediadataholder", QtWarningMsg, QRegularExpression(QStringLiteral("^Could not open media")));
    }
    stream.receiver->setActive(true);

    // Connecting again can't make the certificate trusted, and without a stop the user isn't told.
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    if (gstreamer) {
        verifyExpectedLogMessage();
        verifyExpectedLogMessage();
    }
    QCOMPARE(stream.errorSpy.constFirst().constFirst().toString(), VideoReceiver::refusedCertificateMessage(static_cast<StreamCertificateTrust::Verdict>(verdict)));
    QVERIFY(stream.waitForState(VideoReceiver::State::Stopped));
    QVERIFY(!stream.passedThrough(VideoReceiver::State::Reconnecting));
}

void VideoReceiverContractTest::_testSelfSignedCertificateAccepted_data()
{
    QTest::addColumn<int>("backend");

    QTest::newRow("GStreamer") << int(ContractBackend::GStreamer);
#ifdef QGC_FFMPEG_VIDEO
    QTest::newRow("FFmpeg") << int(ContractBackend::FFmpeg);
#endif
}

void VideoReceiverContractTest::_testSelfSignedCertificateAccepted()
{
    QFETCH(int, backend);
    const auto contractBackend = static_cast<ContractBackend>(backend);
    if (!QSslSocket::supportsSsl()) {
        QSKIP("No TLS backend available");
    }
    const bool gstreamer = (contractBackend == ContractBackend::GStreamer);
    if (gstreamer) {
        GSTTEST_SKIP_UNLESS_FACTORIES("rtspsrc");
    }

    TlsRtspServer server(GPSTest::SERVER_CERT_PEM);
    QVERIFY(server.listen());
    ContractStream stream(contractBackend, /*autoReconnect=*/false);
    QSignalSpy trustedSpy(stream.receiver.get(), &VideoReceiver::certificateTrusted);
    VideoReceiver::Config config = stream.receiver->config();
    config.uri = server.uri();
    config.timeout = std::chrono::seconds(5);
    config.acceptSelfSignedCertificate = true;
    stream.receiver->setConfig(config);
    stream.receiver->setActive(true);

    QVERIFY(stream.waitForDisplay());
    const QString digest = StreamCertificateTrust::digest(QSslCertificate(GPSTest::SERVER_CERT_PEM, QSsl::Pem));
    QCOMPARE(trustedSpy.count(), 1);
    QCOMPARE(trustedSpy.constFirst(), QVariantList({server.endpoint(), digest}));

    // Once saved it is accepted again, and nothing new is told.
    const int connections = server.connections();
    config.trustedCertificate = digest;
    stream.receiver->setConfig(config);
    stream.receiver->restart();
    QVERIFY(stream.waitForState(VideoReceiver::State::Connecting));
    QVERIFY(stream.waitForDisplay());
    QCOMPARE(trustedSpy.count(), 1);
    if (!gstreamer) {
        // Asked for its certificate first, which spares a session that fails for want of it.
        QCOMPARE(server.connections() - connections, 2);
    }

    // Another certificate, though for the same key and names, isn't the trusted one.
    server.setCertificate(GPSTest::ROTATED_CERT_PEM);
    if (gstreamer) {
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^GStreamer error from ")));
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    }
    stream.receiver->restart();
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    if (gstreamer) {
        verifyExpectedLogMessage();
        verifyExpectedLogMessage();
    }
    QCOMPARE(stream.errorSpy.constFirst().constFirst().toString(), VideoReceiver::refusedCertificateMessage(StreamCertificateTrust::Verdict::Changed));
    QCOMPARE(trustedSpy.count(), 1);

    if (!gstreamer) {
        // A server that is gone has no certificate to blame.
        server.close();
        stream.errorSpy.clear();
        stream.receiver->restart();
        QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
        QVERIFY(stream.errorSpy.constFirst().constFirst().toString().startsWith(QStringLiteral("Video stream failed: ")));
    }
}

void VideoReceiverContractTest::_testFollowsDisplayOrientation_data()
{
    QTest::addColumn<int>("backend");
    QTest::addColumn<int>("degrees");
    QTest::addColumn<bool>("mirrored");
    QTest::addColumn<QtVideo::Rotation>("rotation");
    QTest::addColumn<QByteArray>("later");
    QTest::addColumn<bool>("hardware");

    // Qt Multimedia's player doesn't follow it.
    const std::pair<const char*, ContractBackend> backends[] = {
        {"GStreamer", ContractBackend::GStreamer},
#ifdef QGC_FFMPEG_VIDEO
        {"FFmpeg", ContractBackend::FFmpeg},
#endif
    };
    for (const auto& [name, backend] : backends) {
        // The stream tells the turn counterclockwise, and Qt takes it clockwise.
        QTest::addRow("%s, turned", name) << int(backend) << 90 << false << QtVideo::Rotation::Clockwise270 << QByteArray() << false;
        QTest::addRow("%s, upside down", name) << int(backend) << 180 << false << QtVideo::Rotation::Clockwise180 << QByteArray() << false;
        QTest::addRow("%s, mirrored", name) << int(backend) << 0 << true << QtVideo::Rotation::None << QByteArray() << false;
        // The stream mirrors before the turn, and Qt after it.
        QTest::addRow("%s, mirrored and turned", name) << int(backend) << 90 << true << QtVideo::Rotation::Clockwise90 << QByteArray() << false;
        QTest::addRow("%s, as coded", name) << int(backend) << 0 << false << QtVideo::Rotation::None << QByteArray() << false;
        QTest::addRow("%s, past a recovery point", name) << int(backend) << 180 << false << QtVideo::Rotation::Clockwise180 << QByteArray(GstTest::kRecoveryPointSei) << false;
        QTest::addRow("%s, cancelled between keyframes", name)
            << int(backend) << 180 << false << QtVideo::Rotation::Clockwise180 << QByteArray(GstTest::kCancelOrientationSei) << false;
    }
#ifdef QGC_FFMPEG_VIDEO
    // Where the host has a decoder for it. MediaCodec's frames come later, and without what their packets told.
    QTest::newRow("FFmpeg in hardware, mirrored and turned") << int(ContractBackend::FFmpeg) << 90 << true << QtVideo::Rotation::Clockwise90 << QByteArray() << true;
    QTest::newRow("FFmpeg in hardware, cancelled between keyframes")
        << int(ContractBackend::FFmpeg) << 180 << false << QtVideo::Rotation::Clockwise180 << QByteArray(GstTest::kCancelOrientationSei) << true;
#endif
}

void VideoReceiverContractTest::_testFollowsDisplayOrientation()
{
    QFETCH(int, backend);
    QFETCH(int, degrees);
    QFETCH(bool, mirrored);
    QFETCH(QtVideo::Rotation, rotation);
    QFETCH(QByteArray, later);
    QFETCH(bool, hardware);
    const bool cancelled = (later == GstTest::kCancelOrientationSei);

    const QString file = tempFilePath(QStringLiteral("oriented.h264"));
    QVERIFY(GstTest::writeOriented(QString::fromLatin1(GstTest::kH264Stream), file, degrees, mirrored, later));

    // Of every frame shown from the first oriented one on, as only the keyframes, one in five, carry the orientation. A
    // receiver that opens its port amid the sender's first keyframe can miss that one's.
    int frames = 0;
    int asTold = 0;
    QList<bool> asCoded;
    // Ends before them, as it still reports a frame then.
    ContractStream stream(static_cast<ContractBackend>(backend), /*autoReconnect=*/false, file);
    QVERIFY2(stream.sender.error().isEmpty(), qPrintable(stream.sender.error()));
    // Otherwise decoded in software, on every test host alike.
    stream.receiver->setDisplayConfig({.conversionElement = {}, .disablePixelAspectRatio = false, .gpuZeroCopy = hardware});
    (void) connect(stream.output->videoSink(), &QVideoSink::videoFrameChanged, this, [&](const QVideoFrame& frame) {
        const bool oriented = frame.isValid() && (frame.rotation() == rotation) && (frame.mirrored() == mirrored);
        if (oriented || (frames > 0)) {
            ++frames;
            asTold += oriented ? 1 : 0;
            asCoded.append((frame.rotation() == QtVideo::Rotation::None) && !frame.mirrored());
        }
    });
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(VideoReceiver::State::Connecting));
    QVERIFY(stream.sender.start(stream.port));
    if (cancelled) {
        // Turned for the first two frames of each five. Any ten in a row will do, as a slow host drops frames at first.
        const auto turnedInTime = [&asCoded] { return (asCoded.size() >= 10) && (asCoded.last(10).count(true) == 6); };
        QVERIFY_TRUE_WAIT(turnedInTime(), TestTimeout::mediumMs());
        QCOMPARE(asTold + asCoded.count(true), frames);
        return;
    }
    QVERIFY_TRUE_WAIT(frames >= 12, TestTimeout::mediumMs());
    QCOMPARE(asTold, frames);
    QCOMPARE(stream.receiver->pictureOrientation(), (PictureOrientation{rotation, mirrored}));
    QVERIFY_TRUE_WAIT(stream.receiver->videoSize() == ((degrees == 90) ? kContractFrameSize.transposed() : kContractFrameSize), TestTimeout::mediumMs());
}

void VideoReceiverContractTest::_testStreamLossRestartPolicy_data()
{
    QTest::addColumn<int>("backend");
    QTest::addColumn<bool>("autoReconnect");

    QTest::newRow("GStreamer, auto-reconnect") << int(ContractBackend::GStreamer) << true;
    QTest::newRow("GStreamer, no auto-reconnect") << int(ContractBackend::GStreamer) << false;
    QTest::newRow("Qt Multimedia, auto-reconnect") << int(ContractBackend::QtMultimedia) << true;
    QTest::newRow("Qt Multimedia, no auto-reconnect") << int(ContractBackend::QtMultimedia) << false;
#ifdef QGC_FFMPEG_VIDEO
    QTest::newRow("FFmpeg, auto-reconnect") << int(ContractBackend::FFmpeg) << true;
    QTest::newRow("FFmpeg, no auto-reconnect") << int(ContractBackend::FFmpeg) << false;
#endif
}

void VideoReceiverContractTest::_testStreamLossRestartPolicy()
{
    QFETCH(int, backend);
    QFETCH(bool, autoReconnect);
    const auto contractBackend = static_cast<ContractBackend>(backend);
    _ignoreBackendLogs();

    ContractStream stream(contractBackend, autoReconnect);
    QVERIFY(stream.startStreaming());

    // The GStreamer receiver logs the failure it stops at; the others only report it.
    const bool warnsOfStop = !autoReconnect && (contractBackend == ContractBackend::GStreamer);
    if (warnsOfStop) {
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    }
    stream.stateSpy.clear();
    stream.sender.stop();

    if (autoReconnect) {
        // No frame for the timeout is a failure; the receiver connects again without telling the user.
        QVERIFY(stream.waitForState(VideoReceiver::State::Reconnecting));
        QVERIFY(!stream.receiver->decoding());
        QVERIFY(!stream.receiver->stats().valid);

        QVERIFY(stream.sendUntilDisplayed());
        QCOMPARE(stream.receiver->stats().reconnects, 1);
        QVERIFY(stream.errorSpy.isEmpty());
        return;
    }

    QVERIFY(stream.waitForState(VideoReceiver::State::Stopped));
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::shortMs());
    if (warnsOfStop) {
        verifyExpectedLogMessage();
    }
    QVERIFY(!stream.passedThrough(VideoReceiver::State::Reconnecting));
    stream.stateSpy.clear();
    QVERIFY_NO_SIGNAL_WAIT(stream.stateSpy, kContractNoReconnectWindowMs);
    QCOMPARE(stream.errorSpy.count(), 1);
}

void VideoReceiverContractTest::_testSilentServerCountsAsLostOnce_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testSilentServerCountsAsLostOnce()
{
    QFETCH(int, backend);
    _ignoreBackendLogs();

    RtspServer server;
    QVERIFY(server.listen());
    ContractStream stream(static_cast<ContractBackend>(backend), /*autoReconnect=*/true);
    VideoReceiver::Config config = stream.receiver->config();
    config.uri = server.uri();
    stream.receiver->setConfig(config);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForDisplay());

    // A frame after a silence as long as the timeout would have the receiver wait for as long again.
    int lateFrames = 0;
    QElapsedTimer sinceFrame;
    sinceFrame.start();
    (void) connect(stream.output->videoSink(), &QVideoSink::videoFrameChanged, stream.output, [&lateFrames, &sinceFrame](const QVideoFrame& frame) {
        // An output that is cleared shows none.
        if (frame.isValid() && std::chrono::milliseconds(sinceFrame.restart()) >= (kContractTimeout * 0.9)) {
            ++lateFrames;
        }
    });
    server.fallSilent();
    QVERIFY(stream.waitForState(VideoReceiver::State::Reconnecting));
    QCOMPARE(lateFrames, 0);
}

void VideoReceiverContractTest::_testLostH264PacketsDontFreezePicture_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testLostH264PacketsDontFreezePicture()
{
    _testLostPacketsDontFreezePicture(/*h265=*/false);
}

void VideoReceiverContractTest::_testLostH265PacketsDontFreezePicture_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testLostH265PacketsDontFreezePicture()
{
    _testLostPacketsDontFreezePicture(/*h265=*/true);
}

void VideoReceiverContractTest::_testLostPacketsDontFreezePicture(bool h265)
{
    QFETCH(int, backend);
    _ignoreBackendLogs();
    // On a busy host the display queue drops frames, and the keyframe this asks for is held here.
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^No keyframe within")));

    const QString resource = QString::fromLatin1(h265 ? GstTest::kH265Stream : GstTest::kH264Stream);
    const QString scheme = h265 ? QStringLiteral("udp265") : QStringLiteral("udp");
    ContractStream stream(static_cast<ContractBackend>(backend), /*autoReconnect=*/false, resource);
    QVERIFY2(stream.sender.error().isEmpty(), qPrintable(stream.sender.error()));
    VideoReceiver::Config config = stream.receiver->config();
    config.uri = QStringLiteral("%1://127.0.0.1:%2").arg(scheme).arg(stream.port);
    // Longer than a frozen picture is watched below, which is not to end the stream as a stall.
    config.timeout = std::chrono::ceil<std::chrono::seconds>(3 * TestTimeout::mediumDuration());
    stream.receiver->setConfig(config);
    QVERIFY(stream.startStreaming());

    const auto waitForSentFrames = [&stream](int count) {
        const int framesSent = stream.sender.frames();
        return UnitTest::waitForCondition([&stream, framesSent, count] { return stream.sender.frames() >= (framesSent + count); }, TestTimeout::mediumDuration(), u"frames sent");
    };
    // Past the frames a decoder that is slow to start has the display queue drop, and the keyframe they are followed by.
    QVERIFY(waitForSentFrames(GstTest::kStreamFrameRate));
    stream.sender.holdKeyframes(true);
    stream.sender.dropPackets(3);
    QVERIFY(waitForSentFrames(10));
    stream.sender.dropPackets(0);
    // What was on its way to the output before the losses is shown by then.
    QVERIFY(waitForSentFrames(2 * GstTest::kStreamFrameRate));

    // The picture goes on without a keyframe to mend it.
    QSignalSpy shown(stream.output->videoSink(), &QVideoSink::videoFrameChanged);
    if (h265 && (static_cast<ContractBackend>(backend) == ContractBackend::QtMultimedia)) {
        QEXPECT_FAIL("", "Qt defect, seen in Qt 6.12.1: no H.265 picture that refers to a lost one is shown", Continue);
    }
    // Apple's VideoToolbox shows them in software only. In hardware it drops every H.265 picture that refers to a lost
    // one, and seems to do the same with H.264 once the display queue has dropped frames.
    if (!stream.receiver->stats().decoder.startsWith(QLatin1StringView("vtdec"))) {
        // Not a QTRY macro, which checks twice: QEXPECT_FAIL covers the first check only.
        QVERIFY(QTest::qWaitFor([&shown] { return shown.count() >= 10; }, TestTimeout::mediumMs()));
    }

    // A keyframe mends it.
    stream.sender.holdKeyframes(false);
    shown.clear();
    QVERIFY_TRUE_WAIT(shown.count() >= 10, TestTimeout::mediumMs());
    QVERIFY(stream.errorSpy.isEmpty());
    // Qt Multimedia's player doesn't count them.
    QCOMPARE(stream.receiver->stats().packetsLost > 0, static_cast<ContractBackend>(backend) != ContractBackend::QtMultimedia);
}

void VideoReceiverContractTest::_testRestartReopensPort_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testRestartReopensPort()
{
    QFETCH(int, backend);
    _ignoreBackendLogs();

    ContractStream stream(static_cast<ContractBackend>(backend), /*autoReconnect=*/true);
    QVERIFY(stream.startStreaming());

    // The new session binds the port once the old one let it go: no failed attempt, no reconnect. A restart counts
    // reconnects anew.
    stream.stateSpy.clear();
    stream.receiver->restart();
    QVERIFY_TRUE_WAIT(stream.passedThrough(VideoReceiver::State::Connecting), TestTimeout::mediumMs());
    QVERIFY(stream.waitForDisplay());
    QVERIFY(!stream.passedThrough(VideoReceiver::State::Reconnecting));
    QCOMPARE(stream.receiver->stats().reconnects, 0);
    QVERIFY(stream.errorSpy.isEmpty());
}

void VideoReceiverContractTest::_testDeactivateEndsRecording_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testDeactivateEndsRecording()
{
    QFETCH(int, backend);
    if (static_cast<ContractBackend>(backend) == ContractBackend::GStreamer) {
        GSTTEST_SKIP_UNLESS_FACTORIES("matroskamux");
    }
    _ignoreBackendLogs();

    ContractStream stream(static_cast<ContractBackend>(backend), /*autoReconnect=*/false);
    QVERIFY(stream.startStreaming());

    stream.receiver->startRecording(tempFilePath(QStringLiteral("stream.mkv")), VideoReceiver::FileFormat::Mkv);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.recordingStartedSpy, 1, TestTimeout::longMs());
    QVERIFY(stream.receiver->recording());
    const QString file = stream.recordingStartedSpy.constFirst().constFirst().toString();

    // Stopping the stream ends its recording in good order, and leaves no frames, statistics or state behind.
    stream.receiver->setActive(false);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.recordingFinishedSpy, 1, TestTimeout::longMs());
    QCOMPARE(stream.recordingFinishedSpy.constFirst().at(0).toString(), file);
    QVERIFY2(stream.recordingFinishedSpy.constFirst().at(1).toString().isEmpty(), qPrintable(stream.recordingFinishedSpy.constFirst().at(1).toString()));
    QVERIFY(QFileInfo(file).size() > 0);
    QVERIFY(stream.waitForState(VideoReceiver::State::Stopped));
    QVERIFY_TRUE_WAIT(!stream.receiver->recording() && !stream.receiver->decoding() && !stream.receiver->stats().valid, TestTimeout::shortMs());

    // Activating again doesn't bring the recording back. The stream is still sent, so the receiver may be streaming
    // again before it is seen connecting.
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForDisplay());
    QVERIFY(!stream.receiver->recording());
    QCOMPARE(stream.recordingStartedSpy.count(), 1);
    QVERIFY(stream.errorSpy.isEmpty());
}

void VideoReceiverContractTest::_testStreamStoppedForGoodEndsRecording_data()
{
    QTest::addColumn<int>("backend");
    QTest::addColumn<bool>("autoReconnectTurnedOff");

    QTest::newRow("GStreamer, stream lost") << int(ContractBackend::GStreamer) << false;
    QTest::newRow("GStreamer, auto-reconnect turned off") << int(ContractBackend::GStreamer) << true;
    QTest::newRow("Qt Multimedia, stream lost") << int(ContractBackend::QtMultimedia) << false;
    QTest::newRow("Qt Multimedia, auto-reconnect turned off") << int(ContractBackend::QtMultimedia) << true;
#ifdef QGC_FFMPEG_VIDEO
    QTest::newRow("FFmpeg, stream lost") << int(ContractBackend::FFmpeg) << false;
    QTest::newRow("FFmpeg, auto-reconnect turned off") << int(ContractBackend::FFmpeg) << true;
#endif
}

void VideoReceiverContractTest::_testStreamStoppedForGoodEndsRecording()
{
    QFETCH(int, backend);
    QFETCH(bool, autoReconnectTurnedOff);
    const auto contractBackend = static_cast<ContractBackend>(backend);
    const bool gstreamer = (contractBackend == ContractBackend::GStreamer);
    if (gstreamer) {
        GSTTEST_SKIP_UNLESS_FACTORIES("matroskamux");
    }
    _ignoreBackendLogs();

    // Either the stream is lost with auto-reconnect off, or it is turned off while the stream waits to reconnect.
    ContractStream stream(contractBackend, /*autoReconnect=*/autoReconnectTurnedOff);
    QVERIFY(stream.startStreaming());
    stream.receiver->startRecording(tempFilePath(QStringLiteral("stream.mkv")), VideoReceiver::FileFormat::Mkv);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.recordingStartedSpy, 1, TestTimeout::longMs());
    const QString file = stream.recordingStartedSpy.constFirst().constFirst().toString();

    if (gstreamer) {
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    }
    stream.sender.stop();
    if (autoReconnectTurnedOff) {
        QVERIFY(stream.waitForState(VideoReceiver::State::Reconnecting));
        VideoReceiver::Config config = stream.receiver->config();
        config.autoReconnect = false;
        stream.receiver->setConfig(config);
    }

    // The receiver says that the stream stopped, and ends the recording rather than have it wait for frames that
    // won't come.
    QVERIFY(stream.waitForState(VideoReceiver::State::Stopped));
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::shortMs());
    if (gstreamer) {
        verifyExpectedLogMessage();
    }
    QVERIFY_SIGNAL_COUNT_WAIT(stream.recordingFinishedSpy, 1, TestTimeout::longMs());
    QCOMPARE(stream.recordingFinishedSpy.constFirst().at(0).toString(), file);
    QVERIFY(QFileInfo(file).size() > 0);
    QVERIFY_TRUE_WAIT(!stream.receiver->recording(), TestTimeout::shortMs());

    // It takes no other one either.
    stream.receiver->startRecording(tempFilePath(QStringLiteral("second.mkv")), VideoReceiver::FileFormat::Mkv);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 2, TestTimeout::mediumMs());
    QVERIFY(!stream.receiver->recording());
    QCOMPARE(stream.recordingStartedSpy.count(), 1);
}

void VideoReceiverContractTest::_testRecordingBeforeFirstFrame_data()
{
    addBackendRows();
}

void VideoReceiverContractTest::_testRecordingBeforeFirstFrame()
{
    QFETCH(int, backend);
    if (static_cast<ContractBackend>(backend) == ContractBackend::GStreamer) {
        GSTTEST_SKIP_UNLESS_FACTORIES("matroskamux");
    }
    _ignoreBackendLogs();

    ContractStream stream(static_cast<ContractBackend>(backend), /*autoReconnect=*/false);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(VideoReceiver::State::Connecting));

    // Nobody sends the stream yet: the recording is taken on and waits for it, with no file to tell of.
    stream.receiver->startRecording(tempFilePath(QStringLiteral("stream.mkv")), VideoReceiver::FileFormat::Mkv);
    QVERIFY_TRUE_WAIT(stream.receiver->recording(), TestTimeout::shortMs());
    QVERIFY(stream.recordingStartedSpy.isEmpty());

    // It ends when asked to, and leaves nothing behind.
    stream.receiver->stopRecording();
    QVERIFY_TRUE_WAIT(!stream.receiver->recording(), TestTimeout::mediumMs());
    QVERIFY(stream.recordingStartedSpy.isEmpty());
    QVERIFY(stream.recordingFinishedSpy.isEmpty());
    QVERIFY(QDir(tempDirPath()).isEmpty());
    QVERIFY(stream.errorSpy.isEmpty());
}

UT_REGISTER_TEST(VideoReceiverContractTest)
