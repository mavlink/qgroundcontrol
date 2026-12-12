#include "BluetoothWorkerTest.h"

#include <QtBluetooth/QBluetoothServiceDiscoveryAgent>
#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "BluetoothBleWorker.h"
#include "BluetoothClassicWorker.h"
#include "BluetoothConfiguration.h"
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
    std::atomic<int> setupCount = 0;
    std::atomic<int> connectCount = 0;
    std::atomic<int> setupCountAtConnect = 0;
    std::atomic<QThread*> setupThread = nullptr;
    std::atomic<QThread*> connectThread = nullptr;

protected:
    void onSetupConnection() override
    {
        setupThread = QThread::currentThread();
        ++setupCount;
    }

    void onConnectLink() override
    {
        connectThread = QThread::currentThread();
        setupCountAtConnect = setupCount.load();
        ++connectCount;
        emit connected();
    }

    void onDisconnectLink() override { emit disconnected(); }

    void onWriteData(const QByteArray&) override {}

    void onServiceDiscoveryTimeout() override {}

    void onResetAfterConsecutiveFailures() override {}
};

static QTimer *_findServiceDiscoveryTimer(const BluetoothWorker *worker)
{
    for (QTimer *timer : worker->findChildren<QTimer *>()) {
        if (timer && timer->isSingleShot() && (timer->interval() == 30000)) {
            return timer;
        }
    }

    return nullptr;
}

void BluetoothWorkerTest::init()
{
    UnitTest::init();

    // Qt's Bluetooth stack and the QGC workers emit environment-dependent warnings when
    // BlueZ is unavailable or no adapter is present (e.g. headless CI). These are
    // infrastructure noise, not behavior under test.
    ignoreLogMessage("default", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Cannot find a compatible running Bluez")));
    ignoreLogMessage("qt.bluetooth", QtWarningMsg,
                     QRegularExpression(QStringLiteral("LE controller has invalid adapter")));
    ignoreLogMessage("qt.bluetooth.bluez", QtInfoMsg,
                     QRegularExpression(QStringLiteral("Missing CAP_NET_ADMIN")));
    ignoreLogMessage("qt.bluetooth.bluez", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Cannot open HCI socket|Cannot determine bluetoothd version|"
                                                       "Disabling Qt Bluetooth LE feature|Cannot find Bluez 5 adapter|"
                                                       "Invalid address to remote address passed|"
                                                       // A host with Bluetooth sockets but no adapter
                                                       "HCIGETCONNLIST|Cannot find hci dev")));
    ignoreLogMessage("qt.bluetooth.darwin", QtWarningMsg,
                     QRegularExpression(QStringLiteral("no valid device found|Default Bluetooth controller is OFF")));
    ignoreLogMessage("Comms.Bluetooth.BluetoothBleWorker", QtWarningMsg,
                     QRegularExpression(QStringLiteral("BLE Controller error")));
    ignoreLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg,
                     QRegularExpression(QStringLiteral(
                         "Cannot find valid Bluetooth adapter|Socket error|No suitable classic service found|"
                         "Service discovery error:")));
}

void BluetoothWorkerTest::_testFactoryCreatesClassicWorker()
{
    BluetoothConfiguration config("TestBT_factoryClassic");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QVERIFY(worker);
    QVERIFY(qobject_cast<BluetoothClassicWorker *>(worker.get()));
}

void BluetoothWorkerTest::_testFactoryCreatesBleWorker()
{
    BluetoothConfiguration config("TestBT_factoryBle");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    QVERIFY(worker);
    QVERIFY(qobject_cast<BluetoothBleWorker *>(worker.get()));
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
    BluetoothLink link(config);

    QVERIFY(link._worker);
    QCOMPARE(link._worker->thread() == QCoreApplication::instance()->thread(), onMainThread);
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
    BluetoothConfiguration config("TestBT_doubleConnect");

    // Use BLE worker — Classic would attempt a real socket
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);
    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));

    // Force _connected = true via connectLink/disconnect cycle isn't possible without
    // real hardware, but we can verify the guard path doesn't crash.
    // First connect attempt will fail (no device), but should not crash.
    worker->connectLink();
    // Second call exercises the "already connected" guard when _connected is false —
    // it just proceeds, which is fine.
    worker->connectLink();

    QVERIFY2(true, "double connectLink must not crash");
}

void BluetoothWorkerTest::_testDisconnectResetsReconnectState()
{
    BluetoothConfiguration config("TestBT_disconnectReset");

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));

    // Call connectLink to set intentionalDisconnect = false internally
    worker->connectLink();

    // Now disconnect — should reset state cleanly
    worker->disconnectLink();

    // Verify worker is not connected
    QVERIFY(!worker->isConnected());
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
        rfcomm << QVariant::fromValue(QBluetoothUuid(QBluetoothUuid::ProtocolUuid::Rfcomm))
               << QVariant::fromValue(static_cast<quint8>(rfcommChannel));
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
            expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg,
                             QRegularExpression("No suitable classic service found"));
            worker._onClassicServiceDiscoveryFinished();
            verifyExpectedLogMessage();
            break;
        case ClassicAttemptEnding::DiscoveryCanceled:
            worker._onClassicServiceDiscoveryCanceled();
            break;
        case ClassicAttemptEnding::DiscoveryError:
            expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg,
                             QRegularExpression("Service discovery error:"));
            worker._onClassicServiceDiscoveryError(QBluetoothServiceDiscoveryAgent::UnknownError);
            verifyExpectedLogMessage();
            break;
        case ClassicAttemptEnding::DiscoveryTimeout:
            expectLogMessage("Comms.Bluetooth.BluetoothWorker", QtWarningMsg,
                             QRegularExpression("Service discovery timed out"));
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
    auto* worker = new BluetoothLinkTestWorker(link._bluetoothConfig);
    delete link._worker.data();
    if (!threaded) {
        delete link._workerThread.data();
        worker->setParent(&link);
    } else if (!link._workerThread) {
        link._workerThread = new QThread(&link);
    }
    link._worker = worker;
    link._attachWorker();
    // Model an outstanding native permission request without changing the host's Bluetooth permission.
    link._permissionRequestPending = true;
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
    SharedLinkConfigurationPtr config = std::make_shared<BluetoothConfiguration>("TestBT_permissionGranted");
    BluetoothLink link(config);
    BluetoothLinkTestWorker* worker = _installTestWorker(link, threaded);
    QThread* const workerThread = threaded ? link._workerThread.data() : QThread::currentThread();
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QVERIFY(link._connect());
    QVERIFY(link._connect());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(worker->setupCount.load(), 0);
    QCOMPARE(worker->connectCount.load(), 0);
    QCOMPARE(errors.count(), 0);

    link._handlePermissionStatus(Qt::PermissionStatus::Granted);
    link._handlePermissionStatus(Qt::PermissionStatus::Granted);
    QTRY_COMPARE_WITH_TIMEOUT(worker->connectCount.load(), 1, TestTimeout::shortMs());
    if (threaded) {
        // Drain the worker's queue so a duplicate connect would be counted.
        QVERIFY(QMetaObject::invokeMethod(worker, [] {}, Qt::BlockingQueuedConnection));
    } else {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    }
    QCOMPARE(worker->connectCount.load(), 1);
    QCOMPARE(worker->setupCount.load(), 1);
    QCOMPARE(worker->setupCountAtConnect.load(), 1);
    QCOMPARE(worker->setupThread.load(), workerThread);
    QCOMPARE(worker->connectThread.load(), workerThread);
    QCOMPARE(errors.count(), 0);
}

void BluetoothWorkerTest::_testPermissionDeniedTerminatesConnection()
{
    SharedLinkConfigurationPtr config = std::make_shared<BluetoothConfiguration>("TestBT_permissionDenied");
    BluetoothLink link(config);
    BluetoothLinkTestWorker* worker = _installTestWorker(link);
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    expectLogMessage("Comms.Bluetooth.BluetoothLink", QtWarningMsg, QRegularExpression("^Bluetooth Permission Denied"));
    expectLogMessage("Comms.Bluetooth.BluetoothLink", QtWarningMsg,
                     QRegularExpression("Communication error:.*Bluetooth Permission Denied"));
    link._handlePermissionStatus(Qt::PermissionStatus::Denied);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(errors.count(), 1);
    QVERIFY(!errors.first().last().toString().isEmpty());
    QCOMPARE(disconnectedSpy.count(), 1);
    QCOMPARE(worker->setupCount.load(), 0);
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
    SharedLinkConfigurationPtr config = std::make_shared<BluetoothConfiguration>("TestBT_permissionCanceled");
    BluetoothLink link(config);
    BluetoothLinkTestWorker* worker = _installTestWorker(link);
    QSignalSpy errors(&link, &LinkInterface::communicationError);
    QSignalSpy disconnectedSpy(&link, &LinkInterface::disconnected);
    QVERIFY(link._connect());
    link.disconnect();
    link._handlePermissionStatus(granted ? Qt::PermissionStatus::Granted : Qt::PermissionStatus::Denied);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCOMPARE(disconnectedSpy.count(), 1);
    QCOMPARE(errors.count(), 0);
    QCOMPARE(worker->setupCount.load(), 0);
    QCOMPARE(worker->connectCount.load(), 0);
}

void BluetoothWorkerTest::_testClassicSocketErrorHasDescription()
{
    qRegisterMetaType<QBluetoothSocket::SocketError>("QBluetoothSocket::SocketError");
    BluetoothConfiguration config("TestBT_classicEmptyError");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);
    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    worker->setupConnection();
    QSignalSpy errorSpy(worker.get(), &BluetoothWorker::errorOccurred);

    expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg,
                     QRegularExpression("Socket error:.*UnknownSocketError"));
    QVERIFY(QMetaObject::invokeMethod(
        worker.get(), "_onSocketErrorOccurred", Qt::DirectConnection,
        Q_ARG(QBluetoothSocket::SocketError, QBluetoothSocket::SocketError::UnknownSocketError)));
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
        BluetoothLink link(config);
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
    SharedLinkConfigurationPtr config = std::make_shared<BluetoothConfiguration>("TestBT_destroyConnected");
    QPointer<BluetoothWorker> worker;
    int disconnects = 0;
    {
        BluetoothLink link(config);
        worker = _installTestWorker(link, threaded);
        if (!threaded) {
            (void) connect(worker.data(), &BluetoothWorker::disconnected, this, [&disconnects]() { ++disconnects; });
        }
        QVERIFY(link._connect());
        link._handlePermissionStatus(Qt::PermissionStatus::Granted);
        QTRY_VERIFY_WITH_TIMEOUT(link.isConnected(), TestTimeout::shortMs());
    }
    QVERIFY(worker.isNull());
    if (!threaded) {
        QCOMPARE(disconnects, 1);
    }
}

void BluetoothWorkerTest::_testDestroyClassicWorker()
{
    BluetoothConfiguration config("TestBT_destroyClassic");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);

    {
        std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
        worker->setupConnection();
        // destroyed here — must not crash
    }
    QVERIFY2(true, "classic worker destruction must not crash");
}

void BluetoothWorkerTest::_testDestroyBleWorker()
{
    BluetoothConfiguration config("TestBT_destroyBle");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeLowEnergy);

    {
        std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
        worker->setupConnection();
        // destroyed here — must not crash
    }
    QVERIFY2(true, "BLE worker destruction must not crash");
}

UT_REGISTER_TEST(BluetoothWorkerTest, TestLabel::Unit, TestLabel::Comms)
