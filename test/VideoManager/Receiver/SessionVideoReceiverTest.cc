#include "SessionVideoReceiverTest.h"

#include <chrono>

#include <QtCore/QLoggingCategory>
#include <QtMultimedia/QVideoFrame>
#include <QtNetwork/QSslSocket>

#include "ManualScheduler.h"
#include "SessionVideoReceiver.h"
#include "VideoTestHelpers.h"

namespace {

using namespace std::chrono_literals;

Q_LOGGING_CATEGORY(FakeSessionReceiverLog, "Video.Test.FakeSessionReceiver")

constexpr std::chrono::seconds kSessionTimeout{2};
constexpr char kServerUri[] = "rtsp://127.0.0.1:8554/test";
constexpr char kListenUri[] = "udp://127.0.0.1:5600";

/// Its sessions do nothing by themselves.
class FakeSessionReceiver : public SessionVideoReceiver
{
public:
    FakeSessionReceiver(bool notesPackets, RuntimeScheduler& scheduler)
        : SessionVideoReceiver(FakeSessionReceiverLog, notesPackets ? PacketsNoted::Yes : PacketsNoted::No, nullptr, &scheduler)
    {}

    void receivePacket()
    {
        (void) _watchdog.noteSourceFrame(_watchdog.now());
        _supervisor->sessionStreaming();
    }

    void showPicture() { noteShownFrame(QVideoFrame()); }

    void failSession() { fail(QStringLiteral("failed")); }

    int sessions = 0;
    bool displaying = false;
    bool trustsCertificates = false;

protected:
    void onVideoOutputChanged() override {}

    bool hasSession() const override { return _open; }

    void openWhenReady() override { open(); }

    bool canTrustCertificate() const override { return trustsCertificates; }

    void openSession(const VideoStreamUri::FFmpegSource& /*source*/) override
    {
        _open = true;
        ++sessions;
    }

    void closeSession() override { _open = false; }

    bool pictureDue() const override { return displaying; }

    void sampleSession() override {}

    void beginRecording(const QString& /*file*/, FileFormat /*format*/, const RecordingEncoding& /*encoding*/) override { setRecording(true); }

    void endRecording() override { setRecording(false); }

private:
    bool _open = false;
};

struct SessionClock
{
    ManualScheduler clock;
};

struct SessionUnderTest : SessionClock, VideoTestHelpers::SpiedReceiver<FakeSessionReceiver>
{
    explicit SessionUnderTest(const char* uri, bool autoReconnect = true, bool notesPackets = true)
        : SpiedReceiver(std::make_unique<FakeSessionReceiver>(notesPackets, clock))
    {
        receiver->setConfig({.uri = QString::fromLatin1(uri), .timeout = kSessionTimeout, .autoReconnect = autoReconnect});
    }
};

}  // namespace

void SessionVideoReceiverTest::_testSilentSession_data()
{
    QTest::addColumn<QByteArray>("uri");
    QTest::addColumn<bool>("notesPackets");
    QTest::addColumn<bool>("displaying");
    QTest::addColumn<bool>("fails");

    QTest::newRow("server without a packet") << QByteArray(kServerUri) << true << false << true;
    QTest::newRow("server without a picture") << QByteArray(kServerUri) << false << true << true;
    // Neither tells: the player's own network timeout ends such a session.
    QTest::newRow("server without an output, packets not noted") << QByteArray(kServerUri) << false << false << false;
    QTest::newRow("port nobody sends to") << QByteArray(kListenUri) << true << false << false;
}

void SessionVideoReceiverTest::_testSilentSession()
{
    QFETCH(QByteArray, uri);
    QFETCH(bool, notesPackets);
    QFETCH(bool, displaying);
    QFETCH(bool, fails);

    SessionUnderTest stream(uri.constData(), /*autoReconnect=*/true, notesPackets);
    stream.receiver->displaying = displaying;
    stream.receiver->setActive(true);
    QCOMPARE(stream.receiver->sessions, 1);

    // Its first packet and its first picture have five seconds on top of the timeout.
    QVERIFY(stream.clock.advanceBy(kSessionTimeout + 5s));
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Connecting);
    if (fails) {
        QVERIFY(stream.clock.advanceBy(1s));
        QCOMPARE(stream.receiver->state(), VideoReceiver::State::Reconnecting);
    } else {
        QVERIFY(stream.clock.advanceBy(1h));
        QCOMPARE(stream.receiver->state(), VideoReceiver::State::Connecting);
        QCOMPARE(stream.receiver->sessions, 1);
    }
    QVERIFY(stream.errorSpy.isEmpty());
}

void SessionVideoReceiverTest::_testLostStream_data()
{
    QTest::addColumn<bool>("pictureOnly");
    QTest::addColumn<bool>("autoReconnect");
    QTest::addColumn<QString>("reason");

    const QString noPacket = QStringLiteral("no video received for 3 s");
    const QString noPicture = QStringLiteral("no picture for 3 s");
    QTest::newRow("stream lost, auto-reconnect") << false << true << noPacket;
    QTest::newRow("stream lost, no auto-reconnect") << false << false << noPacket;
    QTest::newRow("picture lost, auto-reconnect") << true << true << noPicture;
    QTest::newRow("picture lost, no auto-reconnect") << true << false << noPicture;
}

void SessionVideoReceiverTest::_testLostStream()
{
    QFETCH(bool, pictureOnly);
    QFETCH(bool, autoReconnect);
    QFETCH(QString, reason);

    SessionUnderTest stream(kServerUri, autoReconnect);
    stream.receiver->displaying = true;
    stream.receiver->setActive(true);
    stream.receiver->startRecording(QStringLiteral("unused.mkv"), VideoReceiver::FileFormat::Mkv);
    stream.receiver->receivePacket();
    stream.receiver->showPicture();
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Streaming);
    QVERIFY(stream.receiver->decoding());

    // Not before the timeout is over, which the look at the stream after that finds.
    const auto passSecond = [&stream, pictureOnly] {
        if (pictureOnly) {
            stream.receiver->receivePacket();
        }
        return stream.clock.advanceBy(1s);
    };
    QVERIFY(passSecond() && passSecond());
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Streaming);
    QVERIFY(passSecond());
    QVERIFY(!stream.receiver->decoding());
    QCOMPARE(stream.receiver->sessions, 1);

    if (autoReconnect) {
        QCOMPARE(stream.receiver->state(), VideoReceiver::State::Reconnecting);
        QVERIFY(stream.clock.advanceBy(1s - 1ms));
        QCOMPARE(stream.receiver->sessions, 1);
        QVERIFY(stream.clock.advanceBy(1ms));
        QCOMPARE(stream.receiver->sessions, 2);
        QCOMPARE(stream.receiver->state(), VideoReceiver::State::Connecting);
        QVERIFY(stream.receiver->recording());
        QVERIFY(stream.errorSpy.isEmpty());
        return;
    }

    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Stopped);
    QVERIFY(!stream.receiver->recording());
    QVERIFY(stream.clock.advanceBy(1h));
    QCOMPARE(stream.receiver->sessions, 1);
    QCOMPARE(stream.errorSpy.count(), 1);
    const QString message = stream.errorSpy.constFirst().constFirst().toString();
    QVERIFY2(message.contains(reason), qPrintable(message));
}

void SessionVideoReceiverTest::_testListensAgainWithoutBackoff()
{
    SessionUnderTest stream(kListenUri);
    stream.receiver->setActive(true);
    stream.stateSpy.clear();

    // FFmpeg gave up on a silent port, which a backoff would leave unbound as the stream starts.
    QVERIFY(stream.clock.advanceBy(kSessionTimeout));
    stream.receiver->failSession();
    QCOMPARE(stream.receiver->sessions, 2);
    QVERIFY(stream.stateSpy.isEmpty());

    // One that ends sooner failed for another reason, as a port that is taken.
    QVERIFY(stream.clock.advanceBy(kSessionTimeout - 1ms));
    stream.receiver->failSession();
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Reconnecting);
    QVERIFY(stream.clock.advanceBy(1s));
    QCOMPARE(stream.receiver->sessions, 3);
}

void SessionVideoReceiverTest::_testSilentCertificateCheck()
{
    if (!QSslSocket::supportsSsl()) {
        QSKIP("No TLS backend available");
    }

    SessionUnderTest stream("rtsps://127.0.0.1:8554/test");
    stream.receiver->trustsCertificates = true;
    VideoReceiver::Config config = stream.receiver->config();
    config.trustedCertificate = QStringLiteral("saved");
    stream.receiver->setConfig(config);
    // Asks for the certificate ahead of the session. No event loop runs here, so no answer arrives.
    stream.receiver->setActive(true);
    QVERIFY(stream.clock.advanceBy(kSessionTimeout - 1ms));
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Connecting);
    QVERIFY(stream.clock.advanceBy(1ms));
    QCOMPARE(stream.receiver->state(), VideoReceiver::State::Reconnecting);
    QCOMPARE(stream.receiver->sessions, 0);
}

UT_REGISTER_TEST(SessionVideoReceiverTest)
