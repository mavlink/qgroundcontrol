#include "GstVideoReceiverReconnectTest.h"

#include <array>

#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QUdpSocket>

namespace {

using GstReceiverTest::FileFormat;
using GstReceiverTest::Gate;
using GstReceiverTest::kFirstReconnectDelay;
using GstReceiverTest::kShortWatchdogTimeout;
using GstReceiverTest::loopbackUri;
using GstReceiverTest::ManualReceiver;
using GstReceiverTest::Receiver;
using GstReceiverTest::State;
using GstReceiverTest::udpListenUri;

constexpr char kStuckWorkerWarning[] = "^The worker of .* has run none of its tasks";
// At the seventh check of a held worker, the sixth in a row at which it has run no task.
constexpr int kChecksToStuckReport = 7;
constexpr std::chrono::hours kLongWait{1};

/// A receiver whose checks of its worker follow @p clock.
std::unique_ptr<GstVideoReceiver> checkedBy(ManualScheduler& clock)
{
    return std::make_unique<GstVideoReceiver>(nullptr, GstReceiverTimings{.watchdogInterval = GstReceiverTest::kWatchdogInterval}, &clock);
}

/// Has the receiver check its worker @p checks times, once the tasks the worker is through with have been counted.
bool checkWorker(ManualScheduler& clock, int checks)
{
    QCoreApplication::processEvents();
    return clock.advanceBy(checks * GstVideoReceiver::kHeartbeatInterval);
}

}  // namespace

void GstVideoReceiverReconnectTest::_testPermanentFailureStops()
{
    ManualReceiver stream(QStringLiteral("ftp://127.0.0.1:5600/video"), /*autoReconnect=*/true);
    expectLogMessage("Video.GStreamer.GstSourceFactory", QtWarningMsg, QRegularExpression(QStringLiteral("^Unsupported URI scheme")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    stream.receiver->setActive(true);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(stream.receiver->state(), State::Stopped);
    stream.stateSpy.clear();

    // Recording needs a stream that runs.
    stream.receiver->startRecording(QStringLiteral("unused.mp4"), FileFormat::Mp4);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 2, TestTimeout::mediumMs());
    QVERIFY(stream.recordingSpy.isEmpty());

    // Not even an attempt to reconnect, though autoReconnect is on.
    QVERIFY(stream.advance(kLongWait));
    QVERIFY(stream.stateSpy.isEmpty());
    QCOMPARE(stream.errorSpy.count(), 2);
}

void GstVideoReceiverReconnectTest::_testReconnectBacksOffAfterFailedStart()
{
    QUdpSocket portBlocker;
    QVERIFY(portBlocker.bind(QHostAddress::LocalHost, 0, QAbstractSocket::DontShareAddress));
    ManualReceiver stream(loopbackUri(QLatin1StringView("udp265"), portBlocker.localPort()), /*autoReconnect=*/true);

    // The start fails on the bound port; the retry, once it is free, succeeds.
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^GStreamer error from ")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Failed to start")));
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Reconnecting));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    portBlocker.close();
    QVERIFY(stream.advance(kFirstReconnectDelay - std::chrono::milliseconds(1)));
    QCOMPARE(stream.receiver->state(), State::Reconnecting);
    QVERIFY(stream.advance(std::chrono::milliseconds(1)));
    QCOMPARE(stream.receiver->state(), State::Connecting);
    QVERIFY(stream.errorSpy.isEmpty());
}

void GstVideoReceiverReconnectTest::_testLostStream_data()
{
    QTest::addColumn<bool>("autoReconnect");

    QTest::newRow("auto-reconnect") << true;
    QTest::newRow("no auto-reconnect") << false;
}

void GstVideoReceiverReconnectTest::_testLostStream()
{
    QFETCH(bool, autoReconnect);

    ManualReceiver stream(udpListenUri(), autoReconnect);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Connecting));
    // A port nobody sends to yet hasn't failed, however long that takes.
    QVERIFY(stream.advance(kLongWait));
    QCOMPARE(stream.receiver->state(), State::Connecting);
    QVERIFY(stream.sender.start(stream.udpPort()));
    QVERIFY(stream.waitForState(State::Streaming));

    if (!autoReconnect) {
        expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    }
    stream.sender.stop();
    if (autoReconnect) {
        QVERIFY(stream.advanceToState(State::Reconnecting));
        QVERIFY(stream.advance(kFirstReconnectDelay));
        QCOMPARE(stream.receiver->state(), State::Connecting);
        QVERIFY(stream.errorSpy.isEmpty());
        return;
    }

    QVERIFY(stream.advanceToState(State::Stopped));
    verifyExpectedLogMessage();
    stream.stateSpy.clear();
    QVERIFY(stream.advance(kLongWait));
    QVERIFY(stream.stateSpy.isEmpty());
    QCOMPARE(stream.errorSpy.count(), 1);
}

void GstVideoReceiverReconnectTest::_testUnresponsiveRtspServer_data()
{
    QTest::addColumn<bool>("watchdog");
    QTest::addColumn<bool>("autoReconnect");

    QTest::newRow("rtspsrc gives up") << false << true;
    QTest::newRow("watchdog, auto-reconnect") << true << true;
    QTest::newRow("watchdog, no auto-reconnect") << true << false;
}

void GstVideoReceiverReconnectTest::_testUnresponsiveRtspServer()
{
    QFETCH(bool, watchdog);
    QFETCH(bool, autoReconnect);

    GSTTEST_SKIP_UNLESS_FACTORIES("rtspsrc");
    GstTest::FakeRtspServer server;
    QVERIFY(server.listen());

    // rtspsrc's TCP timeout for the unanswered OPTIONS runs in real time: a second, or out of the watchdog's way.
    GstReceiverTimings timings;
    timings.rtspTcpTimeout = watchdog ? std::chrono::minutes(5) : std::chrono::seconds(1);
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^GStreamer error from |^Video stream stopped:")));
    ManualReceiver stream(server.uri(), autoReconnect, kShortWatchdogTimeout, timings);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Connecting));
    QVERIFY_TRUE_WAIT(server.connections() == 1, TestTimeout::mediumMs());

    if (watchdog) {
        // It counts from its first look at the stream, and finds the stall at the first one after the limit.
        const std::chrono::milliseconds limit = kShortWatchdogTimeout + GStreamer::SourceFactory::kRtspUdpTimeout;
        QVERIFY(stream.advance(timings.watchdogInterval + limit));
        QCOMPARE(stream.receiver->state(), State::Connecting);
        QVERIFY(stream.advance(timings.watchdogInterval));
    }
    if (autoReconnect) {
        QVERIFY(stream.waitForState(State::Reconnecting));
        QVERIFY(stream.advance(kFirstReconnectDelay));
        QVERIFY_TRUE_WAIT(server.connections() == 2, TestTimeout::mediumMs());
        QVERIFY(stream.errorSpy.isEmpty());
    } else {
        QCOMPARE(stream.receiver->state(), State::Stopped);
        QCOMPARE(stream.errorSpy.count(), 1);
        QCOMPARE(server.connections(), 1);
    }
    QVERIFY(!stream.stateSpy.contains(QVariantList{QVariant::fromValue(State::Streaming)}));
}

void GstVideoReceiverReconnectTest::_testRtspUnauthorizedStops()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("rtspsrc");
    GstTest::FakeRtspServer server;
    server.refuseWith(QByteArrayLiteral("401 Unauthorized"));
    QVERIFY(server.listen());

    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^GStreamer error from ")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Video stream stopped:")));
    ManualReceiver stream(server.uri(QStringLiteral("user:wrong@")), /*autoReconnect=*/true);
    stream.receiver->setActive(true);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY2(
        stream.errorSpy.constFirst().constFirst().toString().contains(QLatin1String("user name or password")), qPrintable(stream.errorSpy.constFirst().constFirst().toString()));
    QVERIFY(stream.waitForState(State::Stopped));

    // Not asked again, though autoReconnect is on: a camera may lock an account out over repeated wrong passwords.
    stream.stateSpy.clear();
    QVERIFY(stream.advance(kLongWait));
    QVERIFY(stream.stateSpy.isEmpty());
    QCOMPARE(server.connections(), 1);
}

void GstVideoReceiverReconnectTest::_testRtspWithoutVideoStreamReconnects()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("rtspsrc");
    // No stream the receiver sets up: rtspsrc reports that as a codec it can't find, which no codec would fix, while a
    // camera that offers its video later would.
    GstTest::FakeRtspServer server(QByteArrayLiteral(
        "v=0\r\n"
        "o=- 0 0 IN IP4 127.0.0.1\r\n"
        "s=QGC audio-only test\r\n"
        "c=IN IP4 127.0.0.1\r\n"
        "t=0 0\r\n"
        "m=audio 0 RTP/AVP 97\r\n"
        "a=rtpmap:97 OPUS/48000/2\r\n"
        "a=control:trackID=0\r\n"));
    QVERIFY(server.listen());

    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^GStreamer error from ")));
    ManualReceiver stream(server.uri(), /*autoReconnect=*/true);
    stream.receiver->setActive(true);
    QVERIFY(stream.waitForState(State::Reconnecting));
    QCOMPARE(server.connections(), 1);
    QVERIFY(stream.advance(kFirstReconnectDelay));
    QVERIFY_TRUE_WAIT(server.connections() == 2, TestTimeout::mediumMs());
    QVERIFY(stream.errorSpy.isEmpty());
}

void GstVideoReceiverReconnectTest::_testFailureMessageNamesCause_data()
{
    QTest::addColumn<bool>("rtsp");
    QTest::addColumn<QString>("debug");
    QTest::addColumn<QString>("cause");

    // The element's error text alone is "Could not get/set settings from/on resource." and "Not found".
    QTest::newRow("udp port in use") << false << QStringLiteral("bind failed") << QStringLiteral("bind failed");
    QTest::newRow("rtsp path not found") << true << QStringLiteral("Not Found \\(404\\)") << QStringLiteral("RTSP 404 Not Found");
}

void GstVideoReceiverReconnectTest::_testFailureMessageNamesCause()
{
    QFETCH(bool, rtsp);
    QFETCH(QString, debug);
    QFETCH(QString, cause);

    if (rtsp) {
        GSTTEST_SKIP_UNLESS_FACTORIES("rtspsrc");
    }
    QUdpSocket portBlocker;
    QVERIFY(portBlocker.bind(QHostAddress::LocalHost, 0, QAbstractSocket::DontShareAddress));
    GstTest::FakeRtspServer server;
    server.refuseWith(QByteArrayLiteral("404 Not Found"));
    QVERIFY(server.listen());

    // The log has the element's whole debug string, which spans lines; the user what it says of the cause.
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("(?s)^GStreamer error from .* debug: .*%1").arg(debug)));
    ignoreLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("^Failed to start|^Video stream stopped:")));
    Receiver stream(rtsp ? server.uri() : loopbackUri(QLatin1StringView("udp265"), portBlocker.localPort()),
                    /*autoReconnect=*/false);
    stream.receiver->setActive(true);
    QVERIFY_SIGNAL_COUNT_WAIT(stream.errorSpy, 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    const QString message = stream.errorSpy.constFirst().constFirst().toString();
    QVERIFY2(message.contains(cause), qPrintable(message));
}

void GstVideoReceiverReconnectTest::_testStuckWorkerIsReported()
{
    const QRegularExpression stuckWarning(QString::fromLatin1(kStuckWorkerWarning));
    ManualScheduler clock;
    Receiver stream(checkedBy(clock));
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());

    // A decoder that doesn't return holds its streaming thread, and with it the worker that stops the pipeline.
    auto gate = std::make_shared<Gate>();
    // After the receiver, so that a failed check lets the worker go before the receiver waits for it.
    const auto openGate = qScopeGuard([&gate] { gate->release(); });
    QVERIFY(stream.blockDecoder(gate));

    stream.receiver->restart();
    QVERIFY(checkWorker(clock, kChecksToStuckReport - 1));
    QVERIFY(stream.errorSpy.isEmpty());
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, stuckWarning);
    QVERIFY(checkWorker(clock, 1));
    verifyExpectedLogMessage();
    QCOMPARE(stream.errorSpy.count(), 1);
    const QString message = stream.errorSpy.constFirst().constFirst().toString();
    QVERIFY2(message.contains(QStringLiteral("stopped responding")), qPrintable(message));
    // The frozen picture goes, as that of a stream that gave up.
    QCOMPARE(stream.receiver->state(), State::Stopped);
    QVERIFY(!stream.receiver->decoding());
    // Once, for as long as the worker is stuck.
    QVERIFY(checkWorker(clock, 2 * kChecksToStuckReport));
    QCOMPARE(stream.errorSpy.count(), 1);

    // The decoder returns after all: the worker restarts the stream, and the receiver follows it again.
    gate->release();
    QVERIFY(stream.resumeSending());
    QVERIFY_TRUE_WAIT(stream.receiver->decoding(), TestTimeout::mediumMs());
    QCOMPARE(stream.errorSpy.count(), 1);

    // Stuck once more, now stopping a stream that is no longer wanted: reported again.
    gate = std::make_shared<Gate>();
    QVERIFY(stream.blockDecoder(gate));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, stuckWarning);
    stream.receiver->setActive(false);
    QVERIFY(checkWorker(clock, kChecksToStuckReport));
    verifyExpectedLogMessage();
    QCOMPARE(stream.errorSpy.count(), 2);
    QVERIFY(!stream.receiver->decoding());

    // The worker gets to its requests again, and stops when the receiver goes.
    gate->release();
    bool stopped = false;
    QVERIFY(runOnPipeline(stream.receiver.get(), [&stopped](GstElement* pipeline) { stopped = !pipeline; }));
    QVERIFY(stopped);
    QCOMPARE(stream.errorSpy.count(), 2);
}

void GstVideoReceiverReconnectTest::_testStuckWorkerKeepsMovingPicture()
{
    ManualScheduler clock;
    // Reconnects, so that the worker, once it is let go, doesn't give up on the stream this test stops.
    Receiver stream(checkedBy(clock), udpListenUri(), /*autoReconnect=*/true);
    QVERIFY(stream.startStreaming());
    QVERIFY(stream.display());

    // Stuck elsewhere than in the display, as behind a recorder that doesn't return from a write to a hung network
    // mount: the pipeline goes on decoding without its worker.
    const auto gate = std::make_shared<Gate>();
    const auto openGate = qScopeGuard([gate] { gate->release(); });
    holdWorker(stream.receiver.get(), gate);
    QVERIFY(gate->waitUntilReached(TestTimeout::mediumDuration()));
    QVERIFY(checkWorker(clock, kChecksToStuckReport - 1));
    QSignalSpy frameSpy(stream.videoSink(), &QVideoSink::videoFrameChanged);
    QVERIFY_SIGNAL_COUNT_WAIT(frameSpy, 1, TestTimeout::mediumMs());
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg, QRegularExpression(QString::fromLatin1(kStuckWorkerWarning)));
    QVERIFY(checkWorker(clock, 1));
    verifyExpectedLogMessage();

    // The user is told, and keeps the picture while its frames arrive.
    QCOMPARE(stream.errorSpy.count(), 1);
    QVERIFY(stream.receiver->streaming() && stream.receiver->decoding());

    // Nothing reconnects a stream whose worker is stuck: the last frame of one that stops is not left up as its
    // picture.
    stream.sender.stop();
    QVERIFY_TRUE_WAIT(checkWorker(clock, 1) && !stream.receiver->streaming() && !stream.receiver->decoding(), TestTimeout::mediumMs());
    QCOMPARE(stream.errorSpy.count(), 1);
}

void GstVideoReceiverReconnectTest::_testBusyWorkerIsNotReported()
{
    ManualScheduler clock;
    Receiver stream(checkedBy(clock));
    QVERIFY(stream.startStreaming());

    // Behind with a row of tasks that each take three checks, as stopping and connecting again to a host that answers
    // late does: twice as long in all as a stuck worker is given, and more of them than it takes their checks without
    // a task run to add up to a report.
    const std::array gates{std::make_shared<Gate>(), std::make_shared<Gate>(), std::make_shared<Gate>(), std::make_shared<Gate>()};
    const auto openGates = qScopeGuard([&gates] {
        for (const std::shared_ptr<Gate>& gate : gates) {
            gate->release();
        }
    });
    for (const std::shared_ptr<Gate>& gate : gates) {
        holdWorker(stream.receiver.get(), gate);
    }

    for (const std::shared_ptr<Gate>& gate : gates) {
        // The worker is through with the task before.
        QVERIFY(gate->waitUntilReached(TestTimeout::mediumDuration()));
        QVERIFY(checkWorker(clock, 3));
        QVERIFY(stream.errorSpy.isEmpty());
        gate->release();
    }
    QVERIFY(runOnPipeline(stream.receiver.get(), [](GstElement* /*pipeline*/) {}));
    QCOMPARE(stream.receiver->state(), State::Streaming);
}

UT_REGISTER_TEST(GstVideoReceiverReconnectTest)
