#include "BluetoothWorkerTest.h"

#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothServiceDiscoveryAgent>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtTest/QSignalSpy>

#include "Bluetooth/Support/ScriptedBluetoothWorker.h"
#include "BluetoothBleWorker.h"
#include "BluetoothClassicWorker.h"
#include "BluetoothConfiguration.h"
#include "BluetoothWorker.h"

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

void BluetoothWorkerTest::_testClassicDiscoveryTimerStopsOnFinished()
{
    BluetoothConfiguration config("TestBT_classicTimerFinished");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    auto* classicWorker = qobject_cast<BluetoothClassicWorker*>(worker.get());
    QVERIFY(classicWorker);

    QTimer* serviceTimer = _findServiceDiscoveryTimer(worker.get());
    QVERIFY(serviceTimer);
    serviceTimer->start();
    QVERIFY(serviceTimer->isActive());

    expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg, QRegularExpression("No suitable classic service found"));
    QVERIFY(QMetaObject::invokeMethod(classicWorker, "_onClassicServiceDiscoveryFinished", Qt::DirectConnection));
    verifyExpectedLogMessage();
    QVERIFY(!serviceTimer->isActive());
}

void BluetoothWorkerTest::_testClassicDiscoveryTimerStopsOnCanceled()
{
    BluetoothConfiguration config("TestBT_classicTimerCanceled");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    auto* classicWorker = qobject_cast<BluetoothClassicWorker*>(worker.get());
    QVERIFY(classicWorker);

    QTimer* serviceTimer = _findServiceDiscoveryTimer(worker.get());
    QVERIFY(serviceTimer);
    serviceTimer->start();
    QVERIFY(serviceTimer->isActive());

    QVERIFY(QMetaObject::invokeMethod(classicWorker, "_onClassicServiceDiscoveryCanceled", Qt::DirectConnection));
    QVERIFY(!serviceTimer->isActive());
}

void BluetoothWorkerTest::_testClassicDiscoveryTimerStopsOnError()
{
    qRegisterMetaType<QBluetoothServiceDiscoveryAgent::Error>("QBluetoothServiceDiscoveryAgent::Error");

    BluetoothConfiguration config("TestBT_classicTimerError");
    config.setMode(BluetoothConfiguration::BluetoothMode::ModeClassic);

    std::unique_ptr<BluetoothWorker> worker(BluetoothWorker::create(&config));
    auto* classicWorker = qobject_cast<BluetoothClassicWorker*>(worker.get());
    QVERIFY(classicWorker);

    QTimer* serviceTimer = _findServiceDiscoveryTimer(worker.get());
    QVERIFY(serviceTimer);
    serviceTimer->start();
    QVERIFY(serviceTimer->isActive());

    expectLogMessage("Comms.Bluetooth.BluetoothClassicWorker", QtWarningMsg, QRegularExpression("Service discovery error:"));
    QVERIFY(QMetaObject::invokeMethod(classicWorker, "_onClassicServiceDiscoveryError", Qt::DirectConnection,
                                      Q_ARG(QBluetoothServiceDiscoveryAgent::Error, QBluetoothServiceDiscoveryAgent::Error::UnknownError)));
    verifyExpectedLogMessage();
    QVERIFY(!serviceTimer->isActive());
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

UT_REGISTER_TEST(BluetoothWorkerTest, TestLabel::Unit, TestLabel::Comms)
