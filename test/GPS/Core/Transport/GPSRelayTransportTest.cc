#include "GPSRelayTransportTest.h"

#include <array>
#include <chrono>
#include <memory>
#include <utility>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "GPSCancellation.h"
#include "GPSDriver.h"
#include "GPSRelayDevice.h"
#include "GPSRelayTransport.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "Transport/Support/SessionThread.h"

using namespace std::chrono_literals;
using namespace GPSTest;

namespace {

const QString kLost = QStringLiteral("lost");

/// Longer than any test waits: what ends such a wait is something else.
const QDeadlineTimer kNever(QDeadlineTimer::Forever);

/// A session whose link the test serves on the same thread.
struct RelaySession
{
    explicit RelaySession(std::chrono::milliseconds openTimeout = TestTimeout::longDuration())
        : transport(relay, stop.token(), openTimeout)
    {}

    /// Opens the link as soon as the session asks for it.
    bool open()
    {
        const auto answer = QObject::connect(relay.get(), &GPSRelayDevice::openRequested, relay.get(), [this] {
            relay->linkConnecting();
            relay->linkOpened();
        });
        const bool opened = transport.open().status == GPSOpenStatus::Opened;
        QObject::disconnect(answer);
        return opened;
    }

    void receive(QByteArrayView bytes)
    {
        if (relay->input()->append(bytes)) {
            relay->linkReceived();
        }
    }

    GPSReadResult read(QByteArray& bytes, std::chrono::milliseconds timeout = 0ms)
    {
        std::array<uint8_t, 16> buffer{};
        const GPSReadResult result = transport.read(buffer, timeout);
        bytes = QByteArray(reinterpret_cast<const char*>(buffer.data()), result.bytesRead);
        return result;
    }

    GPSCancelSource stop;
    const std::shared_ptr<GPSRelayDevice> relay = std::make_shared<GPSRelayDevice>();
    GPSRelayTransport transport;
};

}  // namespace

void GPSRelayTransportTest::_openFollowsLink_data()
{
    QTest::addColumn<GPSOpenStatus>("answer");
    QTest::newRow("opened") << GPSOpenStatus::Opened;
    QTest::newRow("refused") << GPSOpenStatus::Error;
    QTest::newRow("permission-denied") << GPSOpenStatus::PermissionDenied;
    QTest::newRow("stopped") << GPSOpenStatus::Cancelled;
    QTest::newRow("silent") << GPSOpenStatus::TimedOut;
}

void GPSRelayTransportTest::_openFollowsLink()
{
    QFETCH(GPSOpenStatus, answer);
    RelaySession session(answer == GPSOpenStatus::TimedOut ? 1ms : TestTimeout::longDuration());
    QSignalSpy closeRequests(session.relay.get(), &GPSRelayDevice::closeRequested);
    connect(session.relay.get(), &GPSRelayDevice::openRequested, this, [&] {
        if (answer != GPSOpenStatus::PermissionDenied) {
            session.relay->linkConnecting();
        }
        // Answered while the session waits.
        QTimer::singleShot(0, session.relay.get(), [&] {
            if (answer == GPSOpenStatus::Opened) {
                session.relay->linkOpened();
            } else if (answer == GPSOpenStatus::Cancelled) {
                session.stop.cancel();
            } else if (answer != GPSOpenStatus::TimedOut) {
                session.relay->linkClosed(QStringLiteral("refused"), answer);
            }
        });
    });
    const GPSOpenResult opened = session.transport.open();
    QCOMPARE(opened.status, answer);
    const bool refused = answer == GPSOpenStatus::Error || answer == GPSOpenStatus::PermissionDenied;
    QCOMPARE(opened.detail, refused ? QStringLiteral("refused") : answer == GPSOpenStatus::TimedOut ? QStringLiteral("Receiver connection timed out") : QString());
    QCOMPARE(session.transport.fatalError(), answer != GPSOpenStatus::Opened);
    // A link nothing waits for any more is taken down, and an answer that comes later opens nothing.
    QCOMPARE(closeRequests.count(), answer == GPSOpenStatus::Opened ? 0 : 1);
    session.relay->linkOpened();
    QCOMPARE(session.transport.fatalError(), answer != GPSOpenStatus::Opened);
}

void GPSRelayTransportTest::_openTimeoutStartsWithConnection()
{
    constexpr auto openTimeout = 1ms;
    RelaySession session(openTimeout);
    // The user answers a permission request long after the timeout, and the device then connects at once.
    connect(session.relay.get(), &GPSRelayDevice::openRequested, this, [&] {
        QTimer::singleShot(50 * openTimeout, session.relay.get(), [&] {
            session.relay->linkConnecting();
            session.relay->linkOpened();
        });
    });
    QCOMPARE(session.transport.open().status, GPSOpenStatus::Opened);
}

void GPSRelayTransportTest::_endFollowsInput()
{
    RelaySession session;
    QVERIFY(session.open());
    // Both arrive in one wait of the read.
    QTimer::singleShot(0, session.relay.get(), [&] {
        session.receive("last");
        session.relay->linkClosed(kLost, GPSOpenStatus::Error);
    });
    QByteArray bytes;
    QCOMPARE(session.read(bytes, TestTimeout::longDuration()).status, GPSReadStatus::Data);
    QCOMPARE(bytes, QByteArray("last"));
    const GPSReadResult ended = session.read(bytes, TestTimeout::longDuration());
    QCOMPARE(ended.status, GPSReadStatus::Closed);
    QCOMPARE(ended.detail, kLost);
    // The empty read with which a driver asks a failed link for its reason.
    QCOMPARE(session.transport.read({}, 0ms).detail, kLost);
}

void GPSRelayTransportTest::_inputBeforeOpen()
{
    RelaySession session;
    // The link stores its first input at once, ahead of its report that it is open.
    connect(session.relay.get(), &GPSRelayDevice::openRequested, this, [&] {
        session.relay->linkConnecting();
        session.receive("first");
        session.relay->linkOpened();
    });
    QCOMPARE(session.transport.open().status, GPSOpenStatus::Opened);
    QByteArray bytes;
    QCOMPARE(session.read(bytes).status, GPSReadStatus::Data);
    QCOMPARE(bytes, QByteArray("first"));
}

void GPSRelayTransportTest::_bufferedReceipts()
{
    RelaySession session;
    QVERIFY(session.open());
    GPSDriverSinks sinks;
    GPSPositionReport fix;
    GPSRTCMFrame correction;
    sinks.onPosition = [&](const auto& report) { fix = report; };
    sinks.onRTCM = [&](const auto& report) { correction = report; };
    GPSDriver driver(GPSType::passive, session.transport, {}, sinks);
    QVERIFY(driver.configure());
    const auto received = MonotonicClock::nowUs() - 7000000;
    const auto sentence = nmeaBytes("GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,");
    QVERIFY(session.relay->input()->append(nmeaBytes("GPHDT,42.0,T") + sentence, received));
    const auto frame = rtcmMessage(1005, 20);
    QVERIFY(!session.relay->input()->append(frame, received + 1000));
    QCOMPARE(driver.receiveOutcome(100ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(fix.navigation.timestampUs, received);
    QVERIFY(qIsNaN(fix.navigation.headingDegrees));
    QCOMPARE(driver.receiveOutcome(100ms).liveness, GPSReceiveLiveness::Data);
    QCOMPARE(correction.bytes, frame);
    QCOMPARE(correction.receivedAtUs, received + 1000);
}

void GPSRelayTransportTest::_correctionDeadline()
{
    RelaySession session;
    QVERIFY(session.open());
    QSignalSpy confirmed(session.relay.get(), &QIODevice::bytesWritten);
    const QDeadlineTimer deadline(5s, Qt::PreciseTimer);
    QDeadlineTimer forwarded;
    connect(session.relay.get(), &GPSRelayDevice::writeRequested, this, [&](const QByteArray&, QDeadlineTimer value) { forwarded = value; });
    const QByteArray frame(GPSTransport::CORRECTION_BUFFER_BYTES, 'c');
    QVERIFY(session.transport.queueCorrection(frame, deadline));
    QCOMPARE(forwarded, deadline);
    QVERIFY(!session.transport.queueCorrection(frame, deadline));
    session.relay->linkWriteExpired(frame.size());
    QVERIFY(confirmed.isEmpty());
    QVERIFY(session.transport.queueCorrection(frame, deadline));
}

void GPSRelayTransportTest::_overflowEndsSession()
{
    RelaySession session;
    QVERIFY(session.open());
    session.receive(QByteArray(GPSTransport::READ_BUFFER_BYTES, 'a'));
    QVERIFY(!session.transport.fatalError());
    session.receive("b");
    // Nothing is read of a stream that has a gap.
    QByteArray bytes;
    const GPSReadResult overflow = session.read(bytes);
    QCOMPARE(overflow.status, GPSReadStatus::Overflow);
    QVERIFY(bytes.isEmpty() && !overflow.detail.isEmpty());
    session.receive("late");
    QCOMPARE(session.read(bytes).status, GPSReadStatus::Overflow);
    QCOMPARE(session.transport.write("command", kNever).status, GPSWriteStatus::Error);
}

void GPSRelayTransportTest::_writeOutcome_data()
{
    QTest::addColumn<int>("confirmed");
    QTest::addColumn<bool>("ends");
    QTest::addColumn<GPSWriteStatus>("expected");
    QTest::newRow("confirmed") << 600 << false << GPSWriteStatus::Completed;
    // A write the link confirmed in full succeeded, whatever became of the link afterwards.
    QTest::newRow("confirmed-then-lost") << 600 << true << GPSWriteStatus::Completed;
    QTest::newRow("half-confirmed") << 300 << false << GPSWriteStatus::TimedOut;
    QTest::newRow("lost") << 0 << true << GPSWriteStatus::Error;
}

void GPSRelayTransportTest::_writeOutcome()
{
    QFETCH(int, confirmed);
    QFETCH(bool, ends);
    QFETCH(GPSWriteStatus, expected);
    const QByteArray command(600, 'c');
    RelaySession session;
    QVERIFY(session.open());
    QSignalSpy closeRequests(session.relay.get(), &GPSRelayDevice::closeRequested);
    connect(session.relay.get(), &GPSRelayDevice::writeRequested, this, [&](const QByteArray& bytes) {
        QCOMPARE(bytes, command);
        QTimer::singleShot(0, session.relay.get(), [&] {
            session.relay->linkWrote(confirmed);
            if (ends) {
                session.relay->linkClosed(kLost, GPSOpenStatus::Error);
            }
        });
    });
    // Only the row that runs into its deadline waits for it.
    const GPSWriteResult written = session.transport.write(command, expected == GPSWriteStatus::TimedOut ? QDeadlineTimer(50ms) : kNever);
    QCOMPARE(written.status, expected);
    QCOMPARE(written.acceptedBytes, 600);
    QCOMPARE(written.writtenBytes, confirmed);
    QCOMPARE(written.detail, expected == GPSWriteStatus::Error ? kLost : QString());
    // Bytes left with the link make the stream uncertain, so the session gives the link up.
    const bool retired = expected != GPSWriteStatus::Completed;
    QCOMPARE(closeRequests.count(), retired ? 1 : 0);
    if (retired) {
        QCOMPARE(session.transport.write(command, kNever).acceptedBytes, 0);
    }
}

void GPSRelayTransportTest::_sessionEndReachesLink()
{
    GPSCancelSource stop;
    auto relay = std::make_shared<GPSRelayDevice>();
    QSignalSpy closeRequests(relay.get(), &GPSRelayDevice::closeRequested);
    auto factory = GPSRelayTransport::factory(relay, 1ms);
    auto transport = factory(stop.token());
    QCOMPARE(closeRequests.count(), 0);
    transport.reset();
    QCOMPARE(closeRequests.count(), 1);
    factory = {};
    relay.reset();
    QCOMPARE(closeRequests.count(), 1);

    // So does the end of a session that never created its transport.
    relay = std::make_shared<GPSRelayDevice>();
    QSignalSpy unused(relay.get(), &GPSRelayDevice::closeRequested);
    factory = GPSRelayTransport::factory(std::move(relay), 1ms);
    QCOMPARE(unused.count(), 0);
    factory = {};
    QCOMPARE(unused.count(), 1);
}

void GPSRelayTransportTest::_bytesCrossThreadsInOrder()
{
    QObject link;
    auto relay = std::make_shared<GPSRelayDevice>();
    auto* const device = relay.get();
    connect(device, &GPSRelayDevice::openRequested, &link, [device] {
        QMetaObject::invokeMethod(device, &GPSRelayDevice::linkConnecting);
        QMetaObject::invokeMethod(device, &GPSRelayDevice::linkOpened);
    });
    connect(device, &GPSRelayDevice::writeRequested, &link, [device, input = relay->input()](const QByteArray& bytes) {
        QMetaObject::invokeMethod(device, &GPSRelayDevice::linkWrote, bytes.size());
        if (input->append(bytes)) {
            QMetaObject::invokeMethod(device, &GPSRelayDevice::linkReceived);
        }
    });
    const auto factory = GPSRelayTransport::factory(std::move(relay), TestTimeout::longDuration());
    // Longer than a link queues for writing at once.
    QByteArray sent;
    for (int i = 0; sent.size() < 3 * GPSTransport::WRITE_BUFFER_BYTES + 100; ++i) {
        sent += QByteArray::number(i) + ' ';
    }
    QByteArray echoed;
    GPSWriteResult written;
    GPSCancelSource stop;
    SessionThread session(stop, [&] {
        const auto transport = factory(stop.token());
        if (transport->open().status != GPSOpenStatus::Opened) {
            return;
        }
        written = transport->write(sent, kNever);
        std::array<uint8_t, 512> buffer{};
        while (echoed.size() < sent.size()) {
            const GPSReadResult read = transport->read(buffer, TestTimeout::longDuration());
            if (read.status != GPSReadStatus::Data) {
                return;
            }
            echoed.append(reinterpret_cast<const char*>(buffer.data()), read.bytesRead);
        }
    });
    QTRY_VERIFY_WITH_TIMEOUT(session.wait(0), TestTimeout::mediumMs());
    QCOMPARE(written.status, GPSWriteStatus::Completed);
    QCOMPARE(written.writtenBytes, sent.size());
    QCOMPARE(echoed, sent);
}

void GPSRelayTransportTest::_linkEndsBeforeSessionStarts()
{
    // The link's end waits for the session, which has no thread yet.
    auto relay = std::make_shared<GPSRelayDevice>();
    auto* const device = relay.get();
    const auto factory = GPSRelayTransport::factory(std::move(relay), TestTimeout::longDuration());
    QMetaObject::invokeMethod(device, &GPSRelayDevice::linkClosed, Qt::QueuedConnection, kLost, GPSOpenStatus::Error);
    GPSOpenResult opened;
    GPSCancelSource stop;
    SessionThread session(stop, [&] { opened = factory(stop.token())->open(); });
    QVERIFY(session.wait(TestTimeout::mediumMs()));
    QCOMPARE(opened.status, GPSOpenStatus::Error);
    QCOMPARE(opened.detail, kLost);
}

UT_REGISTER_TEST_LIGHTWEIGHT(GPSRelayTransportTest)
