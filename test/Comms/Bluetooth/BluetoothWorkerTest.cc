#include "BluetoothWorkerTest.h"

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

class BluetoothLinkTestWorker final : public BluetoothWorker
{
public:
    using BluetoothWorker::BluetoothWorker;
    std::atomic<int> connectCount = 0;
    std::atomic<int> disconnectCount = 0;
    /// Leaves the connection pending, as a device that does not answer does.
    bool answers = true;
    std::atomic<QThread*> connectThread = nullptr;

protected:
    void onConnectLink() override
    {
        connectThread = QThread::currentThread();
        ++connectCount;
        if (answers) {
            emit connected();
        }
    }

    void onDisconnectLink() override
    {
        ++disconnectCount;
        emit disconnected();
    }

    void onWriteData(const QByteArray&) override {}

    void onServiceDiscoveryTimeout() override {}

    void onResetAfterConsecutiveFailures() override {}
};

/// Leaves the permission request outstanding, for the test to answer, without changing the host's Bluetooth permission.
static SharedLinkConfigurationPtr _unansweredPermissionConfig(const QString& name)
{
    return std::make_shared<BluetoothConfiguration>(name, nullptr, [](QObject*, std::function<void(bool)>) {});
}

static QTimer* _findServiceDiscoveryTimer(const BluetoothWorker* worker)
{
    for (QTimer* timer : worker->findChildren<QTimer*>()) {
        if (timer && timer->isSingleShot() && (timer->interval() == 30000)) {
            return timer;
        }
    }

    return nullptr;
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
    std::unique_ptr<BluetoothTest::ScriptedBluetoothWorker> worker(BluetoothTest::ScriptedBluetoothWorker::create({}, nullptr));
    worker->connectLink();
    worker->accept();
    QVERIFY(worker->isConnected());
    expectLogMessage("Comms.Bluetooth.BluetoothWorker", QtWarningMsg, QRegularExpression("Already connected"));
    worker->connectLink();
    verifyExpectedLogMessage();
    QCOMPARE(worker->record->connects, 1);
    QVERIFY(worker->isConnected());
}

void BluetoothWorkerTest::_testDisconnectResetsReconnectState()
{
    std::unique_ptr<BluetoothTest::ScriptedBluetoothWorker> worker(BluetoothTest::ScriptedBluetoothWorker::create({}, nullptr));
    const int baseInterval = worker->reconnectTimer()->interval();
    worker->retry();
    worker->retry();
    QCOMPARE(worker->reconnectAttempts(), 2);
    QVERIFY(worker->reconnectTimer()->interval() > baseInterval);
    worker->reconnectTimer()->start();
    worker->discoveryTimer()->start();
    QVERIFY(worker->reconnectTimer()->isActive() && worker->discoveryTimer()->isActive());

    worker->accept();
    QVERIFY(worker->isConnected());
    worker->disconnectLink();
    QVERIFY(!worker->isConnected());
    QVERIFY(!worker->reconnectTimer()->isActive());
    QVERIFY(!worker->discoveryTimer()->isActive());
    QCOMPARE(worker->reconnectTimer()->interval(), baseInterval);
    QCOMPARE(worker->reconnectAttempts(), 0);
    // A queued retry and repeated teardown must leave the worker stopped.
    worker->retry();
    worker->disconnectLink();
    QCOMPARE(worker->record->connects, 2);
    QCOMPARE(worker->record->disconnects, 1);
    worker->connectLink();
    QCOMPARE(worker->record->connects, 3);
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
    QTimer* serviceTimer = _findServiceDiscoveryTimer(&worker);
    QVERIFY(serviceTimer);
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

BluetoothLinkTestWorker* BluetoothWorkerTest::_installTestWorker(BluetoothLink& link, bool threaded)
{
    auto* worker = new BluetoothLinkTestWorker(link._bluetoothConfig, &link);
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
    BluetoothLinkTestWorker* worker = _installTestWorker(link, threaded);
    QThread* const workerThread = threaded ? link._workerThread.data() : QThread::currentThread();
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QVERIFY(link._connect());
    QVERIFY(link._connect());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(worker->connectCount.load(), 0);
    QCOMPARE(errors.count(), 0);

    link._handlePermission(true);
    link._handlePermission(true);
    QTRY_COMPARE_WITH_TIMEOUT(worker->connectCount.load(), 1, TestTimeout::shortMs());
    if (threaded) {
        // Drain the worker's queue so a duplicate connect would be counted.
        QVERIFY(QMetaObject::invokeMethod(worker, [] {}, Qt::BlockingQueuedConnection));
    } else {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    }
    QCOMPARE(worker->connectCount.load(), 1);
    QCOMPARE(worker->connectThread.load(), workerThread);
    QCOMPARE(errors.count(), 0);
}

void BluetoothWorkerTest::_testPermissionDeniedTerminatesConnection()
{
    SharedLinkConfigurationPtr config = _unansweredPermissionConfig("TestBT_permissionDenied");
    BluetoothLink link(config, nullptr);
    BluetoothLinkTestWorker* worker = _installTestWorker(link);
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
    QCOMPARE(worker->connectCount.load(), 0);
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
    BluetoothLinkTestWorker* worker = _installTestWorker(link);
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    link.disconnect();
    link._handlePermission(granted);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(disconnectedSpy.count(), 1);
    QCOMPARE(errors.count(), 0);
    QCOMPARE(worker->connectCount.load(), 0);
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
    BluetoothLinkTestWorker* worker = _installTestWorker(link, threaded);
    worker->answers = false;
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    link._handlePermission(true);
    QTRY_COMPARE_WITH_TIMEOUT(worker->connectCount.load(), 1, TestTimeout::shortMs());

    link.disconnect();
    // The link ends at once, without waiting for a socket that may never report back.
    QCOMPARE(disconnectedSpy.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(worker->disconnectCount.load(), 1, TestTimeout::shortMs());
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
        worker = _installTestWorker(link, threaded);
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

UT_REGISTER_TEST_LIGHTWEIGHT(BluetoothWorkerTest)
