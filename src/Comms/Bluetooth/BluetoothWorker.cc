#include "BluetoothWorker.h"

#include "BluetoothBleWorker.h"
#include "BluetoothClassicWorker.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(BluetoothWorkerLog, "Comms.Bluetooth.BluetoothWorker")

BluetoothWorker::BluetoothWorker(const BluetoothConfiguration* config, QObject* parent)
    : QObject(parent)
    , _device(config->device())
    , _serviceUuid(QBluetoothUuid(config->serviceUuid()))
    , _readCharacteristicUuid(config->readCharacteristicUuid())
    , _writeCharacteristicUuid(config->writeCharacteristicUuid())
    , _serviceDiscoveryTimer(new QTimer(this))
{
    qCDebug(BluetoothWorkerLog) << this;

    _serviceDiscoveryTimer->setInterval(SERVICE_DISCOVERY_TIMEOUT_MS);
    _serviceDiscoveryTimer->setSingleShot(true);
    (void) connect(_serviceDiscoveryTimer.data(), &QTimer::timeout, this, &BluetoothWorker::_serviceDiscoveryTimeout);
}

BluetoothWorker::~BluetoothWorker()
{
    _intentionalDisconnect = true;

    // Note: subclass destructors handle their own resource cleanup (socket/controller)
    // since virtual dispatch is not available in base destructors.

    QObject::disconnect();

    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->stop();
    }

    qCDebug(BluetoothWorkerLog) << this;
}

bool BluetoothWorker::isConnected() const
{
    return _connected.load();
}

BluetoothWorker* BluetoothWorker::create(const BluetoothConfiguration* config, QObject* parent)
{
    if (config->mode() == BluetoothConfiguration::BluetoothMode::ModeLowEnergy) {
        return new BluetoothBleWorker(config, parent);
    }
    return new BluetoothClassicWorker(config, parent);
}

void BluetoothWorker::connectLink()
{
    _intentionalDisconnect = false;

    if (isConnected()) {
        qCWarning(BluetoothWorkerLog) << "Already connected to" << _device.name();
        return;
    }

    onConnectLink();
}

void BluetoothWorker::disconnectLink()
{
    if (_intentionalDisconnect.exchange(true)) {
        return;
    }

    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->stop();
    }

    onDisconnectLink();
}

void BluetoothWorker::postData(const QByteArray& data)
{
    _postedBytes += data.size();
    (void) QMetaObject::invokeMethod(
        this,
        [this, data] {
            writeData(data);
            _postedBytes -= data.size();
        },
        Qt::QueuedConnection);
}

void BluetoothWorker::writeData(const QByteArray& data)
{
    if (data.isEmpty()) {
        qCWarning(BluetoothWorkerLog) << "Write called with empty data";
        return;
    }

    if (!isConnected()) {
        emit errorOccurred(tr("Device is not connected"));
        return;
    }

    onWriteData(data);
}

void BluetoothWorker::_serviceDiscoveryTimeout()
{
    qCWarning(BluetoothWorkerLog) << "Service discovery timed out after" << SERVICE_DISCOVERY_TIMEOUT_MS << "ms";

    emit errorOccurred(tr("Service discovery timed out"));

    onServiceDiscoveryTimeout();
}
