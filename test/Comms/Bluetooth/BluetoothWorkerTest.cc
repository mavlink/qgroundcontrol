#include "BluetoothWorkerTest.h"

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothServiceDiscoveryAgent>
#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "Bluetooth/Support/ScriptedBluetoothWorker.h"
#include "BluetoothBleWorker.h"
#include "BluetoothClassicWorker.h"
#include "BluetoothConfiguration.h"
#include "BluetoothDeviceReservation.h"
#include "BluetoothLink.h"
#include "BluetoothWorker.h"

#ifdef Q_OS_WIN
#include <objbase.h>
#endif

using BluetoothTest::ScriptedBluetoothWorker;

namespace {

enum class ClassicAttemptEnding
{
    DiscoveryFinished,
    DiscoveryCanceled,
    DiscoveryError,
    DiscoveryTimeout,
    MissingAddress,
    SocketError,
    ServiceNotFoundBeforeDiscovery,
    ServiceNotFoundAfterDiscovery,
};

}  // namespace

/// Leaves the permission request outstanding, for the test to answer, without changing the host's Bluetooth permission.
static SharedLinkConfigurationPtr _unansweredPermissionConfig(const QString& name)
{
    return std::make_shared<BluetoothConfiguration>(name, nullptr, [](QObject*, std::function<void(bool)>) {});
}

void BluetoothWorkerTest::initTestCase()
{
    BluetoothTestBase::initTestCase();
#ifdef Q_OS_WIN
    // QBluetoothSocket releases its native socket only after giving up COM, and crashes if nothing else holds COM.
    // The application's GUI thread does, but this suite runs without one.
    QVERIFY(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
#endif
}

void BluetoothWorkerTest::cleanupTestCase()
{
#ifdef Q_OS_WIN
    CoUninitialize();
#endif
    BluetoothTestBase::cleanupTestCase();
}

void BluetoothWorkerTest::_testFactoryCreatesClassicWorker()
{
    BluetoothConfiguration config("TestBT_factoryClassic");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QVERIFY(worker);
    QVERIFY(qobject_cast<BluetoothClassicWorker*>(worker.get()));
}

void BluetoothWorkerTest::_testFactoryCreatesBleWorker()
{
    BluetoothConfiguration config("TestBT_factoryBle");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QVERIFY(worker);
    QVERIFY(qobject_cast<BluetoothBleWorker*>(worker.get()));
}

void BluetoothWorkerTest::_testBleWriteQueue()
{
    BluetoothConfiguration config("TestBT_bleWriteQueue");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    BluetoothBleWorker worker(&config);
    QSignalSpy errors(&worker, &BluetoothWorker::errorOccurred);

    // Messages much smaller than a packet do not use up the queue sooner.
    constexpr int MESSAGE_BYTES = 21;
    constexpr int MESSAGES = BluetoothBleWorker::MAX_BLE_QUEUE_BYTES / MESSAGE_BYTES;
    for (int i = 0; i < MESSAGES; ++i) {
        QVERIFY(worker._enqueueBleWrite(QByteArray(MESSAGE_BYTES, 'a')));
    }
    QCOMPARE(worker.bytesToWrite(), MESSAGES * MESSAGE_BYTES);
    QVERIFY(errors.isEmpty());

    expectLogMessage("Comms.Bluetooth.BluetoothBleWorker", QtWarningMsg, QRegularExpression("BLE write queue full"));
    QVERIFY(!worker._enqueueBleWrite(QByteArray(MESSAGE_BYTES, 'b')));
    verifyExpectedLogMessage();
    QCOMPARE(errors.size(), 1);
    QCOMPARE(worker.bytesToWrite(), MESSAGES * MESSAGE_BYTES);

    worker._clearBleWriteQueue();
    QCOMPARE(worker.bytesToWrite(), 0);
}

void BluetoothWorkerTest::_testPostedDataCountsAtOnce()
{
    std::unique_ptr<ScriptedBluetoothWorker> worker(ScriptedBluetoothWorker::create({}, nullptr));
    worker->accept();
    worker->postData("one");
    worker->postData("three");
    QVERIFY(worker->record->written.isEmpty());
    QCOMPARE(worker->bytesToWrite(), 8);
    QTRY_COMPARE_WITH_TIMEOUT(worker->bytesToWrite(), 0, TestTimeout::shortMs());
    QCOMPARE(worker->record->written, QByteArray("onethree"));

    worker->disconnectLink();
    worker->postData("rejected");
    QTRY_COMPARE_WITH_TIMEOUT(worker->bytesToWrite(), 0, TestTimeout::shortMs());
    QCOMPARE(worker->record->written, QByteArray("onethree"));
}

void BluetoothWorkerTest::_testLinkWorkerThreadAffinity_data()
{
    QTest::addColumn<BluetoothConfiguration::BluetoothMode>("mode");
    QTest::addColumn<bool>("onMainThread");
#if defined(Q_OS_MACOS)
    const bool classicOnMainThread = true;
#else
    const bool classicOnMainThread = false;
#endif
    QTest::newRow("classic") << BluetoothConfiguration::BluetoothMode::ModeClassic << classicOnMainThread;
    QTest::newRow("low-energy") << BluetoothConfiguration::BluetoothMode::ModeLowEnergy << false;
}

void BluetoothWorkerTest::_testLinkWorkerThreadAffinity()
{
    QFETCH(BluetoothConfiguration::BluetoothMode, mode);
    QFETCH(bool, onMainThread);

    auto bluetoothConfig = std::make_shared<BluetoothConfiguration>("TestBT_workerThreadAffinity");
    bluetoothConfig->setMode(mode);
    SharedLinkConfigurationPtr config = bluetoothConfig;
    BluetoothLink link(config, nullptr);

    // Created here, the worker only moves to the link's thread, if it has one, once access is granted.
    QVERIFY(link._worker);
    QCOMPARE(link._worker->thread(), QCoreApplication::instance()->thread());
    QCOMPARE(link._workerThread.isNull(), onMainThread);
}

void BluetoothWorkerTest::_testInitialState()
{
    BluetoothConfiguration config("TestBT_initialState");

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QVERIFY(!worker->isConnected());
}

void BluetoothWorkerTest::_testWriteEmptyDataEmitsNothing()
{
    BluetoothConfiguration config("TestBT_writeEmpty");

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QSignalSpy errorSpy(worker.get(), &BluetoothWorker::errorOccurred);
    QSignalSpy dataSpy(worker.get(), &BluetoothWorker::dataSent);

    expectLogMessage("Comms.Bluetooth.BluetoothWorker", QtWarningMsg, QRegularExpression("Write called with empty data"));
    worker->writeData(QByteArray());
    verifyExpectedLogMessage();

    // Empty data should be silently dropped — no error, no dataSent
    QCOMPARE(errorSpy.count(), 0);
    QCOMPARE(dataSpy.count(), 0);
}

void BluetoothWorkerTest::_testWriteWhileDisconnectedEmitsError()
{
    BluetoothConfiguration config("TestBT_writeDisconnected");

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QSignalSpy errorSpy(worker.get(), &BluetoothWorker::errorOccurred);

    worker->writeData(QByteArray("hello"));

    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(errorSpy.first().first().toString().contains("not connected"));
}

void BluetoothWorkerTest::_testConnectWhileConnectedWarns()
{
    std::unique_ptr<ScriptedBluetoothWorker> worker(ScriptedBluetoothWorker::create({}, nullptr));
    worker->connectLink();
    worker->accept();
    QVERIFY(worker->isConnected());
    expectLogMessage("Comms.Bluetooth.BluetoothWorker", QtWarningMsg, QRegularExpression("Already connected"));
    worker->connectLink();
    verifyExpectedLogMessage();
    QCOMPARE(worker->record->connects.load(), 1);
    QVERIFY(worker->isConnected());
}

void BluetoothWorkerTest::_testDisconnectStopsWorker()
{
    std::unique_ptr<ScriptedBluetoothWorker> worker(ScriptedBluetoothWorker::create({}, nullptr));
    worker->connectLink();
    worker->accept();
    auto* const discoveryTimer = worker->findChild<QTimer*>();
    QVERIFY(discoveryTimer);
    discoveryTimer->start();
    worker->disconnectLink();
    QVERIFY(!worker->isConnected());
    QVERIFY(!discoveryTimer->isActive());
    worker->disconnectLink();
    QCOMPARE(worker->record->disconnects.load(), 1);
    worker->connectLink();
    QCOMPARE(worker->record->connects.load(), 2);
}

void BluetoothWorkerTest::_testLostConnectionIsNotRetried()
{
    BluetoothConfiguration config("TestBT_lostConnection");
    BluetoothClassicWorker worker(&config);
    worker._setupClassicSocket();
    emit worker._socket->connected();
    QVERIFY(worker.isConnected());
    QSignalSpy disconnectedSpy(&worker, &BluetoothWorker::disconnected);
    emit worker._socket->disconnected();
    QVERIFY(!worker.isConnected());
    QCOMPARE(disconnectedSpy.count(), 1);
    // The link's owner decides whether to connect again, so nothing here may be waiting to.
    for (const auto* timer : worker.findChildren<QTimer*>()) {
        QVERIFY(!timer->isActive());
    }
}

void BluetoothWorkerTest::_testClassicReportsSentBytes()
{
    BluetoothConfiguration config("TestBT_sentBytes");
    BluetoothClassicWorker worker(&config);
    worker._setupClassicSocket();
    QSignalSpy sentSpy(&worker, &BluetoothWorker::bytesWritten);
    emit worker._socket->bytesWritten(7);
    QCOMPARE(sentSpy.count(), 1);
    QCOMPARE(sentSpy.first().first().toLongLong(), 7);
}

void BluetoothWorkerTest::_testClassicServiceSelection_data()
{
    QTest::addColumn<bool>("serialClass");
    QTest::addColumn<bool>("serialUuid");
    QTest::addColumn<int>("channel");
    QTest::addColumn<bool>("accepted");
    QTest::newRow("SPP-class") << true << false << 1 << true;
    QTest::newRow("SPP-service-UUID") << false << true << 2 << true;
    QTest::newRow("other-RFCOMM-profile") << false << false << 3 << false;
#if defined(Q_OS_MACOS)
    const bool acceptedWithoutChannel = false;
#else
    const bool acceptedWithoutChannel = true;
#endif
    QTest::newRow("SPP-without-channel") << true << false << 0 << acceptedWithoutChannel;
}

void BluetoothWorkerTest::_testClassicServiceSelection()
{
    QFETCH(bool, serialClass);
    QFETCH(bool, serialUuid);
    QFETCH(int, channel);
    QFETCH(bool, accepted);

    BluetoothConfiguration config("TestBT_serviceSelection");
    BluetoothClassicWorker worker(&config);
    const QBluetoothUuid serial(QBluetoothUuid::ServiceClassUuid::SerialPort);
    const QBluetoothUuid other(QBluetoothUuid::ServiceClassUuid::ObexObjectPush);
    QBluetoothServiceInfo service;
    service.setServiceUuid(serialUuid ? serial : other);
    QBluetoothServiceInfo::Sequence classes;
    classes << QVariant::fromValue(serialClass ? serial : other);
    service.setAttribute(QBluetoothServiceInfo::ServiceClassIds, classes);
    const auto rfcommProtocols = [](int rfcommChannel) {
        QBluetoothServiceInfo::Sequence rfcomm;
        rfcomm << QVariant::fromValue(QBluetoothUuid(QBluetoothUuid::ProtocolUuid::Rfcomm)) << QVariant::fromValue(static_cast<quint8>(rfcommChannel));
        QBluetoothServiceInfo::Sequence protocols;
        protocols << QVariant::fromValue(rfcomm);
        return protocols;
    };
    service.setAttribute(QBluetoothServiceInfo::ProtocolDescriptorList, rfcommProtocols(channel));

    worker._onClassicServiceDiscovered(service);
    QCOMPARE(worker._classicDiscoveredService.isValid(), accepted);
    if (accepted) {
        QCOMPARE(worker._classicDiscoveredService.serverChannel(), channel);
        QBluetoothServiceInfo nonSerial;
        nonSerial.setServiceUuid(other);
        classes.clear();
        classes << QVariant::fromValue(other);
        nonSerial.setAttribute(QBluetoothServiceInfo::ServiceClassIds, classes);
        nonSerial.setAttribute(QBluetoothServiceInfo::ProtocolDescriptorList, rfcommProtocols(channel + 1));
        worker._onClassicServiceDiscovered(nonSerial);
        QCOMPARE(worker._classicDiscoveredService.serverChannel(), channel);
    }
}

void BluetoothWorkerTest::_testClassicFailedAttemptDisconnectsOnce_data()
{
    QTest::addColumn<ClassicAttemptEnding>("ending");
    QTest::addColumn<int>("errorCount");
    QTest::newRow("empty-cache") << ClassicAttemptEnding::DiscoveryFinished << 1;
    QTest::newRow("canceled") << ClassicAttemptEnding::DiscoveryCanceled << 0;
    QTest::newRow("discovery-error") << ClassicAttemptEnding::DiscoveryError << 1;
    QTest::newRow("timeout") << ClassicAttemptEnding::DiscoveryTimeout << 1;
    QTest::newRow("missing-address") << ClassicAttemptEnding::MissingAddress << 1;
    QTest::newRow("socket-error") << ClassicAttemptEnding::SocketError << 1;
    // The fallback discovery starts, then fails on the test configuration's missing device address.
    QTest::newRow("service-not-found-starts-discovery") << ClassicAttemptEnding::ServiceNotFoundBeforeDiscovery << 2;
    QTest::newRow("service-not-found-after-discovery") << ClassicAttemptEnding::ServiceNotFoundAfterDiscovery << 1;
}

void BluetoothWorkerTest::_testClassicFailedAttemptDisconnectsOnce()
{
    QFETCH(ClassicAttemptEnding, ending);
    QFETCH(int, errorCount);

    BluetoothConfiguration config("TestBT_failedAttempt");
    BluetoothClassicWorker worker(&config);
    worker._connectionPending = true;
    QSignalSpy disconnectedSpy(&worker, &BluetoothWorker::disconnected);
    QSignalSpy errorSpy(&worker, &BluetoothWorker::errorOccurred);
    QStringList events;
    connect(&worker, &BluetoothWorker::errorOccurred, this, [&events]() { events << "error"; });
    connect(&worker, &BluetoothWorker::disconnected, this, [&events]() { events << "disconnected"; });
    QTimer* const serviceTimer = worker._serviceDiscoveryTimer;
    const auto reportSocketError = [this, &worker](QBluetoothSocket::SocketError error) {
        expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg, QRegularExpression("Socket error:"));
        worker._onSocketErrorOccurred(error);
        verifyExpectedLogMessage();
    };

    if (ending != ClassicAttemptEnding::MissingAddress) {
        serviceTimer->start();
    }
    switch (ending) {
    case ClassicAttemptEnding::DiscoveryFinished:
        expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg, QRegularExpression("No suitable classic service found"));
        worker._onClassicServiceDiscoveryFinished();
        verifyExpectedLogMessage();
        break;
    case ClassicAttemptEnding::DiscoveryCanceled:
        worker._onClassicServiceDiscoveryCanceled();
        break;
    case ClassicAttemptEnding::DiscoveryError:
        expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg, QRegularExpression("Service discovery error:"));
        worker._onClassicServiceDiscoveryError(QBluetoothServiceDiscoveryAgent::UnknownError);
        verifyExpectedLogMessage();
        break;
    case ClassicAttemptEnding::DiscoveryTimeout:
        expectLogMessage("Comms.Bluetooth.BluetoothWorker", QtWarningMsg, QRegularExpression("Service discovery timed out"));
        QVERIFY(QMetaObject::invokeMethod(&worker, "_serviceDiscoveryTimeout", Qt::DirectConnection));
        verifyExpectedLogMessage();
        break;
    case ClassicAttemptEnding::MissingAddress:
        worker._startClassicServiceDiscovery();
        break;
    case ClassicAttemptEnding::SocketError:
        reportSocketError(QBluetoothSocket::SocketError::HostNotFoundError);
        break;
    case ClassicAttemptEnding::ServiceNotFoundBeforeDiscovery:
        reportSocketError(QBluetoothSocket::SocketError::ServiceNotFoundError);
        break;
    case ClassicAttemptEnding::ServiceNotFoundAfterDiscovery:
        worker._serviceDiscoveryAttempted = true;
        reportSocketError(QBluetoothSocket::SocketError::ServiceNotFoundError);
        break;
    }

    QCOMPARE(errorSpy.count(), errorCount);
    QCOMPARE(disconnectedSpy.count(), 1);
    QVERIFY(!serviceTimer->isActive());
    QStringList expectedEvents(errorCount, QStringLiteral("error"));
    expectedEvents << QStringLiteral("disconnected");
    QCOMPARE(events, expectedEvents);
    // Qt may finish after reporting an error or cancellation; a retired attempt must stay retired.
    worker._onClassicServiceDiscoveryFinished();
    worker._onClassicServiceDiscoveryCanceled();
    QCOMPARE(disconnectedSpy.count(), 1);
    QCOMPARE(errorSpy.count(), errorCount);
}

ScriptedBluetoothWorker* BluetoothWorkerTest::_installTestWorker(BluetoothLink& link, bool threaded)
{
    auto* worker = ScriptedBluetoothWorker::create({}, &link);
    delete link._worker.data();
    if (!threaded) {
        delete link._workerThread.data();
    } else if (!link._workerThread) {
        link._workerThread = new QThread(&link);
    }
    link._worker = worker;
    link._attachWorker();
    return worker;
}

void BluetoothWorkerTest::_addWorkerThreadingRows()
{
    QTest::addColumn<bool>("threaded");
    QTest::newRow("worker-thread") << true;
    QTest::newRow("link-thread") << false;
}

void BluetoothWorkerTest::_testPermissionDefersConnectionUntilGranted_data()
{
    _addWorkerThreadingRows();
}

void BluetoothWorkerTest::_testPermissionDefersConnectionUntilGranted()
{
    QFETCH(bool, threaded);
    SharedLinkConfigurationPtr config = _unansweredPermissionConfig("TestBT_permissionGranted");
    BluetoothLink link(config, nullptr);
    ScriptedBluetoothWorker* worker = _installTestWorker(link, threaded);
    QThread* const workerThread = threaded ? link._workerThread.data() : QThread::currentThread();
    std::atomic<QThread*> connectThread = nullptr;
    worker->onConnect = [&connectThread] { connectThread = QThread::currentThread(); };
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QVERIFY(link._connect());
    QVERIFY(link._connect());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(worker->record->connects.load(), 0);
    QCOMPARE(errors.count(), 0);

    link._handlePermission(true);
    link._handlePermission(true);
    QTRY_COMPARE_WITH_TIMEOUT(worker->record->connects.load(), 1, TestTimeout::shortMs());
    if (threaded) {
        // Drain the worker's queue so a duplicate connect would be counted.
        QVERIFY(QMetaObject::invokeMethod(worker, [] {}, Qt::BlockingQueuedConnection));
    } else {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    }
    QCOMPARE(worker->record->connects.load(), 1);
    QCOMPARE(connectThread.load(), workerThread);
    QCOMPARE(errors.count(), 0);
}

void BluetoothWorkerTest::_testPermissionDeniedTerminatesConnection()
{
    SharedLinkConfigurationPtr config = _unansweredPermissionConfig("TestBT_permissionDenied");
    BluetoothLink link(config, nullptr);
    ScriptedBluetoothWorker* worker = _installTestWorker(link);
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    expectLogMessage("Comms.Bluetooth.BluetoothLink", QtWarningMsg, QRegularExpression("Communication error:.*Bluetooth Permission Denied"));
    link._handlePermission(false);
    verifyExpectedLogMessage();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(errors.count(), 1);
    QVERIFY(!errors.first().last().toString().isEmpty());
    QCOMPARE(disconnectedSpy.count(), 1);
    QCOMPARE(worker->record->connects.load(), 0);
}

void BluetoothWorkerTest::_testCanceledPermissionDoesNotConnect_data()
{
    QTest::addColumn<bool>("granted");
    QTest::newRow("late-grant") << true;
    QTest::newRow("late-denial") << false;
}

void BluetoothWorkerTest::_testCanceledPermissionDoesNotConnect()
{
    QFETCH(bool, granted);
    SharedLinkConfigurationPtr config = _unansweredPermissionConfig("TestBT_permissionCanceled");
    BluetoothLink link(config, nullptr);
    ScriptedBluetoothWorker* worker = _installTestWorker(link);
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    link.disconnect();
    link._handlePermission(granted);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(disconnectedSpy.count(), 1);
    QCOMPARE(errors.count(), 0);
    QCOMPARE(worker->record->connects.load(), 0);
}

void BluetoothWorkerTest::_testCancelStartedConnection_data()
{
    _addWorkerThreadingRows();
}

void BluetoothWorkerTest::_testCancelStartedConnection()
{
    QFETCH(bool, threaded);
    SharedLinkConfigurationPtr config = _unansweredPermissionConfig("TestBT_cancelStarted");
    BluetoothLink link(config, nullptr);
    ScriptedBluetoothWorker* worker = _installTestWorker(link, threaded);
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    link._handlePermission(true);
    QTRY_COMPARE_WITH_TIMEOUT(worker->record->connects.load(), 1, TestTimeout::shortMs());

    link.disconnect();
    // The link ends at once, without waiting for a socket that may never report back.
    QCOMPARE(disconnectedSpy.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(worker->record->disconnects.load(), 1, TestTimeout::shortMs());
    link.disconnect();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(disconnectedSpy.count(), 1);
}

void BluetoothWorkerTest::_testClassicSocketErrorHasDescription()
{
    qRegisterMetaType<QBluetoothSocket::SocketError>("QBluetoothSocket::SocketError");
    BluetoothConfiguration config("TestBT_classicEmptyError");
    BluetoothClassicWorker worker(&config);
    worker._setupClassicSocket();
    QSignalSpy errorSpy(&worker, &BluetoothWorker::errorOccurred);

    expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg, QRegularExpression("Socket error:.*UnknownSocketError"));
    worker._onSocketErrorOccurred(QBluetoothSocket::SocketError::UnknownSocketError);
    verifyExpectedLogMessage();

    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(errorSpy.first().first().toString().contains("UnknownSocketError"));
}

void BluetoothWorkerTest::_testDestroyUninitializedLink_data()
{
    QTest::addColumn<BluetoothConfiguration::BluetoothMode>("mode");
    QTest::newRow("classic") << BluetoothConfiguration::BluetoothMode::ModeClassic;
    QTest::newRow("low-energy") << BluetoothConfiguration::BluetoothMode::ModeLowEnergy;
}

void BluetoothWorkerTest::_testDestroyUninitializedLink()
{
    QFETCH(BluetoothConfiguration::BluetoothMode, mode);
    auto bluetoothConfig = std::make_shared<BluetoothConfiguration>("TestBT_uninitializedLink");
    bluetoothConfig->setMode(mode);
    SharedLinkConfigurationPtr config = bluetoothConfig;
    QPointer<BluetoothWorker> worker;
    {
        BluetoothLink link(config, nullptr);
        worker = link._worker;
        QVERIFY(worker);
    }
    QVERIFY(worker.isNull());
}

void BluetoothWorkerTest::_testDestroyConnectedLinkReleasesWorker_data()
{
    _addWorkerThreadingRows();
}

void BluetoothWorkerTest::_testDestroyConnectedLinkReleasesWorker()
{
    QFETCH(bool, threaded);
    SharedLinkConfigurationPtr config = _unansweredPermissionConfig("TestBT_destroyConnected");
    QPointer<BluetoothWorker> worker;
    int disconnects = 0;
    {
        BluetoothLink link(config, nullptr);
        ScriptedBluetoothWorker* const scripted = _installTestWorker(link, threaded);
        scripted->onConnect = [scripted] { scripted->accept(); };
        worker = scripted;
        if (!threaded) {
            (void) connect(worker.data(), &BluetoothWorker::disconnected, this, [&disconnects]() { ++disconnects; });
        }
        QVERIFY(link._connect());
        link._handlePermission(true);
        QTRY_VERIFY_WITH_TIMEOUT(link.isConnected(), TestTimeout::shortMs());
    }
    QVERIFY(worker.isNull());
    if (!threaded) {
        QCOMPARE(disconnects, 1);
    }
}

void BluetoothWorkerTest::_testStoppedClassicWorkerIgnoresLateEvents()
{
    BluetoothConfiguration config(QStringLiteral("Cancelled discovery"));
    BluetoothClassicWorker worker(&config);
    QSignalSpy connected(&worker, &BluetoothWorker::connected);
    QSignalSpy errors(&worker, &BluetoothWorker::errorOccurred);
    QSignalSpy disconnected(&worker, &BluetoothWorker::disconnected);
    worker.disconnectLink();

    QVERIFY(QMetaObject::invokeMethod(&worker, "_onSocketConnected", Qt::DirectConnection));
    QVERIFY(connected.isEmpty());
    QVERIFY(!worker.isConnected());
    QVERIFY(QMetaObject::invokeMethod(
        &worker, "_onSocketErrorOccurred", Qt::DirectConnection, Q_ARG(QBluetoothSocket::SocketError, QBluetoothSocket::SocketError::ServiceNotFoundError)));
    QVERIFY(QMetaObject::invokeMethod(&worker, "_onClassicServiceDiscoveryFinished", Qt::DirectConnection));
    QVERIFY(QMetaObject::invokeMethod(
        &worker, "_onClassicServiceDiscoveryError", Qt::DirectConnection, Q_ARG(QBluetoothServiceDiscoveryAgent::Error, QBluetoothServiceDiscoveryAgent::Error::UnknownError)));
    QVERIFY(errors.isEmpty());
    QVERIFY(disconnected.isEmpty());
    QVERIFY(!worker.findChild<QBluetoothServiceDiscoveryAgent*>());
    QVERIFY(!worker.findChild<QBluetoothSocket*>());
    for (auto* timer : worker.findChildren<QTimer*>()) {
        QVERIFY(!timer->isActive());
    }
}

void BluetoothWorkerTest::_testDestroyWorker_data()
{
    QTest::addColumn<bool>("ble");
    QTest::newRow("classic") << false;
    QTest::newRow("ble") << true;
}

void BluetoothWorkerTest::_testDestroyWorker()
{
    QFETCH(bool, ble);
    BluetoothConfiguration config(QStringLiteral("Destroy worker"));
    if (ble) {
        config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    }
    auto owner = std::make_unique<QObject>();
    QPointer<BluetoothWorker> worker = BluetoothWorker::create(&config, owner.get());
    QList<QPointer<QTimer>> timers;
    for (auto* timer : worker->findChildren<QTimer*>()) {
        timer->start();
        timers.append(timer);
    }
    QVERIFY(!timers.isEmpty());
    owner.reset();
    QVERIFY(!worker);
    for (const auto& timer : std::as_const(timers)) {
        QVERIFY(!timer);
    }
}

UT_REGISTER_TEST(BluetoothWorkerTest)
