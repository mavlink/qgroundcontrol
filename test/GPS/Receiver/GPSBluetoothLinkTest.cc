#include "GPSBluetoothLinkTest.h"

#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothAddress>
#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QCoreApplication>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QMetaObject>
#include <QtCore/QScopeGuard>
#include <QtCore/QSemaphore>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "BluetoothConfiguration.h"
#include "BluetoothDeviceReservation.h"
#include "GPSBluetoothDiscovery.h"
#include "GPSBluetoothLink.h"
#include "GPSCancellation.h"
#include "GPSReceiverBluetooth.h"
#include "GPSReceiverWorker.h"
#include "GPSTransport.h"
#include "Receiver/Support/ScriptedBluetooth.h"
#include "Transport/Support/SessionThread.h"

using namespace GPSTest;

namespace {

const QString kAddress = QStringLiteral("00:11:22:AA:BB:CC");
const QString kName = QStringLiteral("Survey receiver");

}  // namespace

void GPSBluetoothLinkTest::_linkCarriesBytesAndStopsItsWorker_data()
{
    QTest::addColumn<bool>("workerThread");
    QTest::newRow("application-thread") << false;
    QTest::newRow("own-thread") << true;
}

void GPSBluetoothLinkTest::_linkCarriesBytesAndStopsItsWorker()
{
    QFETCH(bool, workerThread);
    // The Bluetooth end of a session on this thread, and the session's transport on a thread of its own, as a
    // receiver worker runs it.
    ScriptedBluetooth bluetooth;
    bluetooth.workerThread = workerThread;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    QVERIFY(side.supported());
    QVERIFY(GPSReceiverBluetooth::validAddress(kAddress));
    // An address is six bytes, and without one there is nothing to connect.
    QVERIFY(!GPSReceiverBluetooth::validAddress(QStringLiteral("00:11:22:AA:BB")));
    QVERIFY(!side.transportFactory(QStringLiteral("00:11:22:AA:BB"), kName));
    const auto factory = side.transportFactory(kAddress, kName);
    QVERIFY(factory);
    GPSCancelSource stop;
    QSemaphore wrote;
    QSemaphore ended;
    QSemaphore release;
    GPSOpenResult opened;
    GPSWriteResult written;
    QByteArray reply;
    GPSReadResult last;
    bool fatal = false;
    SessionThread session(stop, [&] {
        const auto transport = factory(stop.token());
        opened = transport->open();
        written = transport->write("command", QDeadlineTimer(QDeadlineTimer::Forever));
        wrote.release();
        std::array<uint8_t, 16> buffer{};
        last = transport->read(buffer, TestTimeout::longDuration());
        reply = QByteArray(reinterpret_cast<const char*>(buffer.data()), last.bytesRead);
        last = transport->read(buffer, TestTimeout::longDuration());
        fatal = transport->fatalError();
        ended.release();
        // The session keeps its transport, as a worker does while it ends.
        release.acquire();
    });
    const auto unblock = qScopeGuard([&] { release.release(); });

    // What the session writes reaches the worker, whose report of it completes the write.
    QVERIFY(QTest::qWaitFor([&] { return wrote.tryAcquire(); }, TestTimeout::mediumMs()));
    QCOMPARE(opened.status, GPSOpenStatus::Opened);
    QCOMPARE(written.status, GPSWriteStatus::Completed);
    QCOMPARE(written.writtenBytes, 7);
    QCOMPARE(bluetooth.asked().written, QByteArray("command"));
    QCOMPARE(bluetooth.asked().device.address(), QBluetoothAddress(kAddress));
    QCOMPARE(bluetooth.asked().device.name(), kName);

    // What the worker receives reaches the session, and so does the loss of the link, with the worker's reason.
    ScriptedBluetoothWorker* const worker = bluetooth.worker();
    QCOMPARE(worker->thread() != QThread::currentThread(), workerThread);
    QMetaObject::invokeMethod(worker, [worker] {
        worker->receive("reply");
        worker->lose(QStringLiteral("Link lost"));
    });
    QVERIFY(QTest::qWaitFor([&] { return ended.tryAcquire(); }, TestTimeout::mediumMs()));
    QCOMPARE(reply, QByteArray("reply"));
    QCOMPARE(last.status, GPSReadStatus::Closed);
    QCOMPARE(last.detail, QStringLiteral("Link lost"));
    QVERIFY(fatal);

    // The worker is stopped when the link ends, so that it does not search the device for another service, while the
    // session still has its transport.
    QTRY_COMPARE_WITH_TIMEOUT(bluetooth.asked().disconnects.load(), 1, TestTimeout::mediumMs());
    QVERIFY(bluetooth.worker());
    // With the session, the end of the link goes, and its worker with it.
    release.release();
    QTRY_VERIFY_WITH_TIMEOUT(bluetooth.workers.last().isNull(), TestTimeout::mediumMs());
    QCOMPARE(bluetooth.asked().connects.load(), 1);
    QCOMPARE(bluetooth.asked().disconnects.load(), 1);
}

void GPSBluetoothLinkTest::_queuedBytesAreNotSent()
{
    ScriptedBluetooth bluetooth;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) {
        worker->accept();
        worker->onWrite = [worker](const QByteArray& data) {
            worker->queued(data);
            worker->lose(QStringLiteral("Link lost"));
        };
    };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    const auto factory = side.transportFactory(kAddress, kName);
    GPSCancelSource stop;
    GPSWriteResult written;
    SessionThread session(stop, [&] {
        const auto transport = factory(stop.token());
        if (transport->open().status == GPSOpenStatus::Opened) {
            written = transport->write("command", QDeadlineTimer(QDeadlineTimer::Forever));
        }
    });
    QTRY_VERIFY_WITH_TIMEOUT(session.wait(0), TestTimeout::mediumMs());
    QCOMPARE(written.status, GPSWriteStatus::Error);
    QCOMPARE(written.acceptedBytes, 7);
    QCOMPARE(written.writtenBytes, 0);
}

void GPSBluetoothLinkTest::_correctionsReachSilentReceiver()
{
    ScriptedBluetooth bluetooth;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiverWorker worker(side.transportFactory(kAddress, kName), GPSType::passive, {.baudRate = GPSTransport::BRIDGE_BAUDRATE});
    worker.setEndsWhenIdle(false);
    QSignalSpy ready(&worker, &GPSReceiverWorker::receiverReady);
    QSignalSpy errors(&worker, &GPSReceiverWorker::connectionError);
    worker.start();
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, TestTimeout::mediumMs());

    // This thread runs the link. While it dispatches nothing, a correction expires on its way to the socket.
    worker.sendCorrection("late", QDeadlineTimer(50));
    QThread::sleep(std::chrono::milliseconds(100));
    QTRY_COMPARE_WITH_TIMEOUT(worker.correctionsExpired(), 1, TestTimeout::shortMs());
    QCOMPARE(worker.correctionsAccepted(), 0);

    const QByteArray frame = QByteArrayLiteral("correction");
    worker.sendCorrection(frame, QDeadlineTimer(5000));
    QTRY_COMPARE_WITH_TIMEOUT(bluetooth.asked().written, frame, TestTimeout::shortMs());
    worker.stop();
    QVERIFY(worker.wait(TestTimeout::shortDuration()));
    QVERIFY(errors.isEmpty());
}

void GPSBluetoothLinkTest::_abandonedCommandIsNotSent_data()
{
    QTest::addColumn<GPSWriteStatus>("expected");
    QTest::newRow("timed-out") << GPSWriteStatus::TimedOut;
    QTest::newRow("cancelled") << GPSWriteStatus::Cancelled;
}

void GPSBluetoothLinkTest::_abandonedCommandIsNotSent()
{
    QFETCH(GPSWriteStatus, expected);
    ScriptedBluetooth bluetooth;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    const auto factory = side.transportFactory(kAddress, kName);
    GPSCancelSource stop;
    QSemaphore opened;
    QSemaphore stalled;
    GPSWriteResult written;
    SessionThread session(stop, [&] {
        const auto transport = factory(stop.token());
        const bool open = transport->open().status == GPSOpenStatus::Opened;
        opened.release();
        stalled.acquire();
        if (open && expected == GPSWriteStatus::Cancelled) {
            // Dispatched while the write waits.
            QTimer::singleShot(0, [&] { stop.cancel(); });
        }
        written = transport->write("command", expected == GPSWriteStatus::TimedOut ? QDeadlineTimer(50) : QDeadlineTimer(QDeadlineTimer::Forever));
    });
    const auto unblock = qScopeGuard([&] { stalled.release(); });
    QVERIFY(QTest::qWaitFor([&] { return opened.tryAcquire(); }, TestTimeout::mediumMs()));

    // This thread dispatches nothing until the session has given up on its command and is gone.
    stalled.release();
    QVERIFY(session.wait(TestTimeout::mediumMs()));
    QCOMPARE(written.status, expected);
    QCOMPARE(written.acceptedBytes, 7);
    QCOMPARE(written.writtenBytes, 0);
    QTRY_VERIFY_WITH_TIMEOUT(side.findChildren<GPSBluetoothLink*>().isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(bluetooth.asked().connects.load(), 1);
    QCOMPARE(bluetooth.asked().written, QByteArray());
}

void GPSBluetoothLinkTest::_blockedWriteOnlyDelaysItsWorker()
{
    // Qt's Android sockets block while the device takes no data.
    ScriptedBluetooth bluetooth;
    bluetooth.workerThread = true;
    QSemaphore blocked;
    QSemaphore unblock;
    bluetooth.onConnect = [&](ScriptedBluetoothWorker* worker) {
        worker->onWrite = [&](const QByteArray&) {
            blocked.release();
            unblock.acquire();
        };
        worker->accept();
    };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    const auto unblockAtExit = qScopeGuard([&] { unblock.release(2); });
    GPSReceiverWorker session(side.transportFactory(kAddress, kName), GPSType::passive, {.baudRate = GPSTransport::BRIDGE_BAUDRATE});
    session.setEndsWhenIdle(false);
    QSignalSpy ready(&session, &GPSReceiverWorker::receiverReady);
    session.start();
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, TestTimeout::mediumMs());
    session.sendCorrection("first", QDeadlineTimer(5000));
    session.sendCorrection("second", QDeadlineTimer(5000));
    QVERIFY(QTest::qWaitFor([&] { return blocked.tryAcquire(); }, TestTimeout::mediumMs()));

    // This thread goes on, and can end the session. Only the device stays taken until its worker is done.
    session.stop();
    QVERIFY(session.wait(TestTimeout::shortDuration()));
    bool released = false;
    QObject context;
    side.afterRelease(kAddress, &context, [&] { released = true; });
    QCoreApplication::processEvents();
    QVERIFY(!released);
    QVERIFY(!side.transportFactory(kAddress, kName));

    unblock.release();
    QTRY_VERIFY_WITH_TIMEOUT(released, TestTimeout::mediumMs());
    QCOMPARE(bluetooth.asked().written, QByteArray("first"));
    QCOMPARE(bluetooth.asked().disconnects.load(), 1);
    QVERIFY(side.transportFactory(kAddress, kName));
}

void GPSBluetoothLinkTest::_inputIsBoundedWhileSessionStalls()
{
    ScriptedBluetooth bluetooth;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    const auto factory = side.transportFactory(kAddress, kName);
    GPSCancelSource stop;
    QSemaphore opened;
    QSemaphore stalled;
    GPSReadResult read;
    SessionThread session(stop, [&] {
        const auto transport = factory(stop.token());
        (void) transport->open();
        opened.release();
        stalled.acquire();
        std::array<uint8_t, 16> buffer{};
        read = transport->read(buffer, TestTimeout::longDuration());
    });
    const auto unblock = qScopeGuard([&] { stalled.release(); });
    QVERIFY(QTest::qWaitFor([&] { return opened.tryAcquire(); }, TestTimeout::mediumMs()));

    const QByteArray packet(1024, 'a');
    for (qint64 sent = 0; sent <= 2 * GPSTransport::READ_BUFFER_BYTES; sent += packet.size()) {
        bluetooth.worker()->receive(packet);
    }
    // An event on its way to the session would still share the packet.
    QVERIFY(packet.isDetached());
    stalled.release();
    QTRY_VERIFY_WITH_TIMEOUT(session.wait(0), TestTimeout::mediumMs());
    QCOMPARE(read.status, GPSReadStatus::Overflow);
    QCOMPARE(read.bytesRead, 0);
}

void GPSBluetoothLinkTest::_linkRefusesToOpen_data()
{
    QTest::addColumn<QString>("refusal");
    QTest::addColumn<QString>("reason");
    // The device does not answer, as the socket of the classic worker reports it.
    QTest::newRow("device") << QStringLiteral("device") << QStringLiteral("Host is down");
    QTest::newRow("permission") << QStringLiteral("permission") << GPSBluetoothLink::tr("Bluetooth permission was denied");
    QTest::newRow("no-worker") << QStringLiteral("no-worker") << GPSBluetoothLink::tr("Bluetooth is not available");
    // A build without Bluetooth sockets has no link to open.
    QTest::newRow("unsupported") << QStringLiteral("unsupported") << QString();
}

void GPSBluetoothLinkTest::_linkRefusesToOpen()
{
    QFETCH(QString, refusal);
    QFETCH(QString, reason);
    ScriptedBluetooth bluetooth;
    bluetooth.permitted = refusal != QStringLiteral("permission");
    bluetooth.supported = refusal != QStringLiteral("unsupported");
    bluetooth.onConnect = [reason](ScriptedBluetoothWorker* worker) { worker->refuse(reason); };
    GPSBluetoothPlatform platform = bluetooth.platform();
    if (refusal == QStringLiteral("no-worker")) {
        platform.createWorker = [](const QBluetoothDeviceInfo&, QObject*) -> BluetoothWorker* { return nullptr; };
    }
    GPSReceiverBluetooth side(nullptr, platform);
    const auto factory = side.transportFactory(kAddress, kName);
    if (!bluetooth.supported) {
        QVERIFY(!side.supported());
        QVERIFY(!factory);
        QVERIFY(!side.discovery());
        return;
    }
    QVERIFY(factory);
    GPSCancelSource stop;
    GPSOpenResult opened;
    bool fatal = false;
    SessionThread session(stop, [&] {
        const auto transport = factory(stop.token());
        opened = transport->open();
        fatal = transport->fatalError();
    });

    // The session's open fails with the reason, at once instead of when its wait for the link runs out.
    QTRY_VERIFY_WITH_TIMEOUT(session.wait(0), TestTimeout::mediumMs());
    QCOMPARE(opened.status, bluetooth.permitted ? GPSOpenStatus::Error : GPSOpenStatus::PermissionDenied);
    QCOMPARE(opened.detail, reason);
    QVERIFY(fatal);
    // The end of the link goes with the session, and a worker that tried is stopped first.
    QTRY_VERIFY_WITH_TIMEOUT(side.findChildren<GPSBluetoothLink*>().isEmpty(), TestTimeout::mediumMs());
    if (refusal == QStringLiteral("device")) {
        QCOMPARE(bluetooth.asked().connects.load(), 1);
        QCOMPARE(bluetooth.asked().disconnects.load(), 1);
        QVERIFY(bluetooth.workers.last().isNull());
    } else {
        // Without the permission, or a worker, no connection is asked for.
        QVERIFY(bluetooth.workers.isEmpty());
    }
}

void GPSBluetoothLinkTest::_delayedPermission_data()
{
    QTest::addColumn<GPSOpenStatus>("expected");
    QTest::newRow("grant-then-connect") << GPSOpenStatus::Opened;
    QTest::newRow("grant-then-timeout") << GPSOpenStatus::TimedOut;
}

void GPSBluetoothLinkTest::_delayedPermission()
{
    QFETCH(GPSOpenStatus, expected);
    ScriptedBluetooth bluetooth;
    if (expected == GPSOpenStatus::Opened) {
        bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    }
    auto platform = bluetooth.platform();
    // Shorter than the user takes to answer the permission request.
    platform.openTimeout = std::chrono::milliseconds(1);
    platform.requestPermission = [](QObject* context, std::function<void(bool)> answer) { QTimer::singleShot(50, context, [answer = std::move(answer)] { answer(true); }); };
    GPSReceiverBluetooth side(nullptr, platform);
    const auto factory = side.transportFactory(kAddress, kName);
    GPSCancelSource stop;
    // On the link's own thread, which answers a connection before the timeout can run out.
    const auto transport = factory(stop.token());
    QCOMPARE(transport->open().status, expected);
    QCOMPARE(bluetooth.workers.size(), 1);
}

void GPSBluetoothLinkTest::_permissionAfterCancellation_data()
{
    QTest::addColumn<bool>("closeFirst");
    QTest::newRow("behind-the-close") << true;
    QTest::newRow("ahead-of-the-close") << false;
}

void GPSBluetoothLinkTest::_permissionAfterCancellation()
{
    QFETCH(bool, closeFirst);
    ScriptedBluetooth bluetooth;
    GPSBluetoothPlatform platform = bluetooth.platform();
    std::function<void(bool)> answer;
    platform.requestPermission = [&](QObject*, std::function<void(bool)> callback) { answer = std::move(callback); };
    GPSReceiverBluetooth side(nullptr, platform);
    const auto factory = side.transportFactory(kAddress, kName);
    GPSCancelSource stop;
    GPSOpenResult result;
    SessionThread session(stop, [&] { result = factory(stop.token())->open(); });
    QTRY_VERIFY_WITH_TIMEOUT(answer, TestTimeout::mediumMs());
    stop.cancel();
    QVERIFY(session.wait(TestTimeout::mediumMs()));
    QCOMPARE(result.status, GPSOpenStatus::Cancelled);
    // No event was dispatched since the session asked to close the link.
    auto* const link = side.findChild<GPSBluetoothLink*>();
    QVERIFY(link);
    (void) QMetaObject::invokeMethod(link, [answer] { answer(true); }, closeFirst ? Qt::QueuedConnection : Qt::DirectConnection);
    QTRY_VERIFY_WITH_TIMEOUT(side.findChildren<GPSBluetoothLink*>().isEmpty(), TestTimeout::mediumMs());
    QVERIFY(bluetooth.workers.isEmpty());
}

void GPSBluetoothLinkTest::_discoveryIsTheLinkConfiguration()
{
    // The build's Bluetooth side, which scans nothing and connects nothing before it is asked to.
    GPSReceiverBluetooth side;
    if (!side.supported()) {
        QSKIP("Receivers do not connect over Bluetooth in this build");
    }
    GPSBluetoothDiscovery* const discovery = side.discovery();
    QVERIFY(discovery);
    // Created once, and the side's.
    QCOMPARE(side.discovery(), discovery);
    QCOMPARE(discovery->parent(), &side);

    // It scans with the configuration of a Bluetooth link in its classic mode, the mode of the serial port profile.
    auto* const configuration = discovery->findChild<BluetoothConfiguration*>();
    QVERIFY(configuration);
    QCOMPARE(configuration->mode(), BluetoothConfiguration::BluetoothMode::ModeClassic);
    QVERIFY(!discovery->scanning() && !discovery->scanCompleted());
    QSignalSpy errors(discovery, &GPSBluetoothDiscovery::errorOccurred);
    emit configuration->errorOccurred(QStringLiteral("Radio off"));
    QCOMPARE(errors.count(), 1);
    QBluetoothDeviceInfo found(QBluetoothAddress(kAddress), kName, 0);
    found.setCoreConfigurations(QBluetoothDeviceInfo::BaseRateCoreConfiguration);
    QVERIFY(QMetaObject::invokeMethod(configuration, "_deviceDiscovered", Qt::DirectConnection, Q_ARG(QBluetoothDeviceInfo, found)));
    QCOMPARE(discovery->devices(), (QList<GPSBluetoothDevice>{{.address = kAddress, .name = kName}}));
}

UT_REGISTER_TEST(GPSBluetoothLinkTest)
