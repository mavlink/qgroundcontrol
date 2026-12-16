#include "BluetoothLink.h"

#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

#include "BluetoothDeviceReservation.h"
#include "BluetoothWorker.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(BluetoothLinkLog, "Comms.Bluetooth.BluetoothLink")

/*===========================================================================*/

BluetoothLink::BluetoothLink(SharedLinkConfigurationPtr& config, std::unique_ptr<BluetoothDeviceReservation> reservation, QObject* parent)
    : LinkInterface(config, parent)
    , _reservation(std::move(reservation))
    , _bluetoothConfig(qobject_cast<BluetoothConfiguration*>(config.get()))
{
    if (!_bluetoothConfig) {
        qCCritical(BluetoothLinkLog) << "Invalid BluetoothConfiguration";
        return;
    }

#if defined(Q_OS_MACOS)
    // Qt's IOBluetooth (Classic) backend requires a CFRunLoop, which ordinary QThreads lack.
    // CoreBluetooth (BLE) dispatches on its own queue, so it keeps a worker thread.
    const bool workerOnMainThread = _bluetoothConfig->mode() == BluetoothConfiguration::BluetoothMode::ModeClassic;
#else
    const bool workerOnMainThread = false;
#endif

    if (!workerOnMainThread) {
        _workerThread = new QThread(this);
    } else if (QThread::currentThread() != QCoreApplication::instance()->thread()) {
        qCCritical(BluetoothLinkLog) << "macOS Classic Bluetooth link must be created on the main thread";
        return;
    }
    _worker = BluetoothWorker::create(_bluetoothConfig, this);

    qCDebug(BluetoothLinkLog) << this;

    _attachWorker();

    (void) connect(_bluetoothConfig, &BluetoothConfiguration::errorOccurred, this, &BluetoothLink::_onErrorOccurred);
}

void BluetoothLink::_attachWorker()
{
    if (_workerThread) {
        const bool lowEnergy = _bluetoothConfig->mode() == BluetoothConfiguration::BluetoothMode::ModeLowEnergy;
        const QString threadName = lowEnergy ? QStringLiteral("BLE_%1") : QStringLiteral("Bluetooth_%1");
        _workerThread->setObjectName(threadName.arg(_bluetoothConfig->name()));
    }

    (void) connect(_worker.data(), &BluetoothWorker::connected, this, &BluetoothLink::_onConnected, Qt::QueuedConnection);
    (void) connect(_worker.data(), &BluetoothWorker::disconnected, this, &BluetoothLink::_onDisconnected, Qt::QueuedConnection);
    (void) connect(_worker.data(), &BluetoothWorker::errorOccurred, this, &BluetoothLink::_onErrorOccurred, Qt::QueuedConnection);
    (void) connect(_worker.data(), &BluetoothWorker::dataReceived, this, &BluetoothLink::_onDataReceived, Qt::QueuedConnection);
    (void) connect(_worker.data(), &BluetoothWorker::dataSent, this, &BluetoothLink::_onDataSent, Qt::QueuedConnection);
    (void) connect(_worker.data(), &BluetoothWorker::rssiUpdated, this, &BluetoothLink::_onRssiUpdated, Qt::QueuedConnection);
}

BluetoothLink::~BluetoothLink()
{
    if (_workerThread) {
        if (_workerThread->isRunning() && _connectedCache && _worker) {
            (void) QMetaObject::invokeMethod(_worker, "disconnectLink", Qt::QueuedConnection);
        }

        _shutdownWorkerThread(_workerThread, BluetoothLinkLog());
    } else if (_worker) {
        _worker->disconnectLink();
        // Destroy the socket before releasing its address.
        delete _worker.data();
    }

    qCDebug(BluetoothLinkLog) << this;
}

bool BluetoothLink::isConnected() const
{
    return _connectedCache.load();
}

bool BluetoothLink::_connect()
{
    if (!_worker) {
        return false;
    }
    if (_bluetoothConfig) {
        _bluetoothConfig->stopScan();
    }
    if (std::exchange(_connectPending, true)) {
        return true;
    }
    // LinkManager must register the link before a synchronous denial can report disconnection.
    return QMetaObject::invokeMethod(this, &BluetoothLink::_checkPermission, Qt::QueuedConnection);
}

void BluetoothLink::disconnect()
{
    if (_disconnectedEmitted) {
        return;
    }
    if (_workerReady && _worker) {
        (void) QMetaObject::invokeMethod(_worker.data(), &BluetoothWorker::disconnectLink, Qt::QueuedConnection);
        if (_connectedCache) {
            return;
        }
    }
    // Cancelling a pending socket need not produce a disconnected signal.
    _onDisconnected();
}

void BluetoothLink::_onConnected()
{
    // LinkManager creates a new link for a retry. A queued success cannot revive this one.
    if (_disconnectedEmitted || _connectedCache.exchange(true)) {
        return;
    }
    emit connected();
}

void BluetoothLink::_onDisconnected()
{
    _connectedCache = false;
    if (!_disconnectedEmitted.exchange(true)) {
        // Can release the last shared_ptr to this link: neither this function nor its direct callers
        // may touch members after this point.
        emit disconnected();
    }
}

void BluetoothLink::_onErrorOccurred(const QString& errorString)
{
    if (_disconnectedEmitted) {
        return;
    }
    qCWarning(BluetoothLinkLog) << "Communication error:" << errorString;

    if (!_bluetoothConfig) {
        emit communicationError(tr("Bluetooth Link Error"), errorString);
        return;
    }

    const QString linkType = (_bluetoothConfig->mode() == BluetoothConfiguration::BluetoothMode::ModeLowEnergy) ? tr("Bluetooth Low Energy") : tr("Bluetooth");

    emit communicationError(tr("%1 Link Error").arg(linkType), tr("Link %1: (Device: %2) %3").arg(_bluetoothConfig->name(), _bluetoothConfig->device().name(), errorString));
}

void BluetoothLink::_onDataReceived(const QByteArray& data)
{
    emit bytesReceived(this, data);
}

void BluetoothLink::_onDataSent(const QByteArray& data)
{
    emit bytesSent(this, data);
}

void BluetoothLink::_onRssiUpdated(qint16 rssi)
{
    if (_bluetoothConfig) {
        _bluetoothConfig->setConnectedRssi(rssi);
    }
}

void BluetoothLink::_writeBytes(const QByteArray& bytes)
{
    if (_worker && _workerReady) {
        (void) QMetaObject::invokeMethod(_worker.data(), "writeData", Qt::QueuedConnection, Q_ARG(QByteArray, bytes));
    }
}

void BluetoothLink::_checkPermission()
{
    if (!_disconnectedEmitted) {
        _bluetoothConfig->requestPermission(this, [this](bool granted) { _handlePermission(granted); });
    }
}

void BluetoothLink::_handlePermission(bool granted)
{
    if (_disconnectedEmitted || !_worker || !std::exchange(_connectPending, false)) {
        return;
    }
    if (!granted) {
        _onErrorOccurred(tr("Bluetooth Permission Denied"));
        _onDisconnected();
        return;
    }

    if (!_workerReady && _workerThread) {
        // Keep ownership here until the worker thread can process deferred deletion.
        _workerThread->start();
        if (!_workerThread->isRunning()) {
            _onErrorOccurred(tr("Failed to start Bluetooth worker thread"));
            _onDisconnected();
            return;
        }
        _worker->setParent(nullptr);
        _worker->moveToThread(_workerThread.data());
        (void) connect(_workerThread.data(), &QThread::finished, _worker.data(), &QObject::deleteLater);
    }
    _workerReady = true;
    (void) QMetaObject::invokeMethod(_worker.data(), &BluetoothWorker::connectLink, Qt::QueuedConnection);
}
