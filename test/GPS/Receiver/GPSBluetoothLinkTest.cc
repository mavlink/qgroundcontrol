#include "GPSBluetoothLinkTest.h"

#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothAddress>
#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QMetaObject>
#include <QtCore/QScopeGuard>
#include <QtCore/QSemaphore>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "BluetoothConfiguration.h"
#include "BluetoothDeviceReservation.h"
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

void GPSBluetoothLinkTest::_linkCarriesBytesAndStopsItsWorker()
{
    // The Bluetooth end of a session on this thread, and the session's transport on a thread of its own, as a
    // receiver worker runs it.
    ScriptedBluetooth bluetooth;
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
    bluetooth.worker()->receive("reply");
    bluetooth.worker()->lose(QStringLiteral("Link lost"));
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

    const QByteArray frame = QByteArrayLiteral("correction");
    worker.sendCorrection(frame);
    QTRY_COMPARE_WITH_TIMEOUT(bluetooth.asked().written, frame, TestTimeout::shortMs());
    worker.stop();
    QVERIFY(worker.wait(TestTimeout::shortDuration()));
    QVERIFY(errors.isEmpty());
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

void GPSBluetoothLinkTest::_permissionAfterCancellation()
{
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
    // The answer arrives behind the session's end, before the link is deleted.
    auto* const link = side.findChild<GPSBluetoothLink*>();
    QVERIFY(link);
    (void) QMetaObject::invokeMethod(link, [answer] { answer(true); }, Qt::QueuedConnection);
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
    QObject* const discovery = side.discovery();
    QVERIFY(discovery);
    // Created once, and the side's.
    QCOMPARE(side.discovery(), discovery);
    QCOMPARE(discovery->parent(), &side);

    // It is the configuration of a Bluetooth link in its classic mode, the mode of the serial port profile.
    auto* const configuration = qobject_cast<BluetoothConfiguration*>(discovery);
    QVERIFY(configuration);
    QCOMPARE(configuration->mode(), BluetoothConfiguration::BluetoothMode::ModeClassic);
    QVERIFY(!configuration->scanning());

    // What the device picker uses of it: the model and its entries, the scan and its error.
    const QMetaObject* const meta = discovery->metaObject();
    QVERIFY(meta->indexOfProperty("devicesModel") >= 0);
    QVERIFY(meta->indexOfProperty("scanning") >= 0);
    QVERIFY(meta->indexOfProperty("scanCompleted") >= 0);
    QVERIFY(meta->indexOfMethod("startScan()") >= 0);
    QVERIFY(meta->indexOfMethod("stopScan()") >= 0);
    QVERIFY(meta->indexOfSignal("errorOccurred(QString)") >= 0);
    QBluetoothDeviceInfo found(QBluetoothAddress(kAddress), kName, 0);
    found.setCoreConfigurations(QBluetoothDeviceInfo::BaseRateCoreConfiguration);
    QVERIFY(QMetaObject::invokeMethod(discovery, "_deviceDiscovered", Qt::DirectConnection, Q_ARG(QBluetoothDeviceInfo, found)));
    const QVariantList devices = discovery->property("devicesModel").toList();
    QCOMPARE(devices.size(), 1);
    QCOMPARE(devices.first().toMap().value(QStringLiteral("name")).toString(), kName);
    QCOMPARE(devices.first().toMap().value(QStringLiteral("address")).toString(), kAddress);
}

UT_REGISTER_TEST(GPSBluetoothLinkTest)
