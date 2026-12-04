#include "BluetoothClassicWorker.h"

#include <QtCore/QMetaEnum>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(BluetoothClassicWorkerLog, "Comms.Bluetooth.BluetoothClassicWorker")
QGC_LOGGING_CATEGORY(BluetoothClassicWorkerVerboseLog, "Comms.Bluetooth.BluetoothClassicWorker.Verbose")

BluetoothClassicWorker::BluetoothClassicWorker(const BluetoothConfiguration *config, QObject *parent)
    : BluetoothWorker(config, parent)
{
}

void BluetoothClassicWorker::onSetupConnection()
{
    _setupClassicSocket();
}

void BluetoothClassicWorker::onConnectLink()
{
    qCDebug(BluetoothClassicWorkerLog) << "Attempting to connect to" << _device.name() << "Mode: Classic";
    _connectionPending = true;
    _serviceDiscoveryAttempted = false;

    // Destroy stale socket — QBluetoothSocket must be recreated after errors
    if (_socket) {
        _socket->disconnect();
        _socket->deleteLater();
        _socket = nullptr;
    }

    _setupClassicSocket();

    if (!_socket) {
        emit errorOccurred(tr("Socket not available"));
        _finishConnectionAttempt();
        return;
    }

#if defined(Q_OS_MACOS)
    // Full SDP discovery can close the baseband connection immediately before
    // RFCOMM opens on macOS. Paired devices already have their SPP channel cached.
    _startClassicServiceDiscovery();
#else
    _socket->connectToService(_device.address(), SPP_UUID);
#endif
}

void BluetoothClassicWorker::onDisconnectLink()
{
    if (_classicDiscovery && _classicDiscovery->isActive()) {
        _classicDiscovery->stop();
    }

    if (_socket) {
        _socket->disconnectFromService();
    }
    _finishConnectionAttempt();
}

void BluetoothClassicWorker::onWriteData(const QByteArray &data)
{
    _writeClassicData(data);
}

void BluetoothClassicWorker::onServiceDiscoveryTimeout()
{
    if (_classicDiscovery && _classicDiscovery->isActive()) {
        _classicDiscovery->stop();
    }
    _finishConnectionAttempt();
}

void BluetoothClassicWorker::onResetAfterConsecutiveFailures()
{
    // Classic Bluetooth has no special reset — just let reconnect proceed
}

BluetoothClassicWorker::~BluetoothClassicWorker()
{
    _intentionalDisconnect = true;
    disconnectLink();

    if (_socket) {
        _socket->disconnect();
        if (_socket->state() == QBluetoothSocket::SocketState::ConnectedState) {
            _socket->disconnectFromService();
        }
        _socket->deleteLater();
    }
}

void BluetoothClassicWorker::_setupClassicSocket()
{
    if (_socket) {
        return;
    }

    _socket = new QBluetoothSocket(QBluetoothServiceInfo::RfcommProtocol, this);

    (void) connect(_socket.data(), &QBluetoothSocket::connected, this, &BluetoothClassicWorker::_onSocketConnected);
    (void) connect(_socket.data(), &QBluetoothSocket::disconnected, this, &BluetoothClassicWorker::_onSocketDisconnected);
    (void) connect(_socket.data(), &QBluetoothSocket::readyRead, this, &BluetoothClassicWorker::_onSocketReadyRead);
    (void) connect(_socket.data(), &QBluetoothSocket::errorOccurred, this, &BluetoothClassicWorker::_onSocketErrorOccurred);

    if (BluetoothClassicWorkerLog().isDebugEnabled()) {
        (void) connect(_socket.data(), &QBluetoothSocket::bytesWritten, this, &BluetoothClassicWorker::_onSocketBytesWritten);

        (void) connect(_socket.data(), &QBluetoothSocket::stateChanged, this,
                      [](QBluetoothSocket::SocketState state) {
            qCDebug(BluetoothClassicWorkerLog) << "Bluetooth Socket State Changed:" << state;
        });
    }
}

void BluetoothClassicWorker::_writeClassicData(const QByteArray &data)
{
    if (!_socket || !_socket->isWritable()) {
        emit errorOccurred(tr("Socket is not writable"));
        return;
    }

    qint64 totalBytesWritten = 0;
    while (totalBytesWritten < data.size()) {
        const qint64 bytesWritten = _socket->write(data.constData() + totalBytesWritten,
                                                   data.size() - totalBytesWritten);
        if (bytesWritten == -1) {
            emit errorOccurred(tr("Write failed: %1").arg(_socket->errorString()));
            return;
        } else if (bytesWritten == 0) {
            emit errorOccurred(tr("Write returned 0 bytes"));
            return;
        }
        totalBytesWritten += bytesWritten;
    }

    emit dataSent(data.first(totalBytesWritten));
}

void BluetoothClassicWorker::_onSocketConnected()
{
    qCDebug(BluetoothClassicWorkerLog) << "=== Classic Bluetooth Connection Established ===" << _device.name();
    qCDebug(BluetoothClassicWorkerLog) << "  Address:" << _device.address().toString();
    qCDebug(BluetoothClassicWorkerLog) << "  Protocol: RFCOMM (SPP)";

    _connected = true;
    _connectionPending = false;
    _reconnectAttempts = 0;
    _consecutiveFailures = 0;
    emit connected();
}

void BluetoothClassicWorker::_onSocketDisconnected()
{
    qCDebug(BluetoothClassicWorkerLog) << "Socket disconnected from device:" << _device.name();
    _connected = false;
    _connectionPending = false;
    emit disconnected();

    if (!_intentionalDisconnect.load() && _socket && _reconnectTimer) {
        qCDebug(BluetoothClassicWorkerLog) << "Starting reconnect timer";
        _reconnectTimer->start();
    }
}

void BluetoothClassicWorker::_onSocketReadyRead()
{
    if (!_socket) {
        return;
    }

    const QByteArray data = _socket->readAll();
    if (!data.isEmpty()) {
        qCDebug(BluetoothClassicWorkerVerboseLog) << _device.name() << "Received" << data.size() << "bytes";
        emit dataReceived(data);
    }
}

void BluetoothClassicWorker::_onSocketBytesWritten(qint64 bytes)
{
    qCDebug(BluetoothClassicWorkerVerboseLog) << _device.name() << "Wrote" << bytes << "bytes";
}

void BluetoothClassicWorker::_onSocketErrorOccurred(QBluetoothSocket::SocketError socketError)
{
    QString errorString;
    if (_socket) {
        errorString = _socket->errorString();
    } else {
        errorString = tr("Socket error: Null Socket");
    }

    if (errorString.trimmed().isEmpty()) {
        const QString errorName = QString::fromLatin1(
            QMetaEnum::fromType<QBluetoothSocket::SocketError>().valueToKey(static_cast<int>(socketError)));
        errorString = tr("Bluetooth socket error: %1").arg(errorName);
    }

    qCWarning(BluetoothClassicWorkerLog) << "Socket error:" << socketError << errorString;
    emit errorOccurred(errorString);

    _consecutiveFailures++;

    // Attempt service discovery for service-related errors only
    if (!_serviceDiscoveryAttempted && ((socketError == QBluetoothSocket::SocketError::ServiceNotFoundError) ||
                                        (socketError == QBluetoothSocket::SocketError::UnsupportedProtocolError))) {
        qCDebug(BluetoothClassicWorkerLog) << "Service-related error, attempting fallback discovery";
        _startClassicServiceDiscovery();
        return;
    }
    _finishConnectionAttempt();
}

void BluetoothClassicWorker::_startClassicServiceDiscovery()
{
    _serviceDiscoveryAttempted = true;
    if (_device.address().isNull()) {
        emit errorOccurred(tr("Bluetooth device address is not available"));
        _finishConnectionAttempt();
        return;
    }

    if (_classicDiscovery && _classicDiscovery->isActive()) {
        return;
    }

    if (!_classicDiscovery) {
        _classicDiscovery = new QBluetoothServiceDiscoveryAgent(this);
        _classicDiscovery->setRemoteAddress(_device.address());
        (void) connect(_classicDiscovery.data(), &QBluetoothServiceDiscoveryAgent::serviceDiscovered,
                       this, &BluetoothClassicWorker::_onClassicServiceDiscovered);
        (void) connect(_classicDiscovery.data(), &QBluetoothServiceDiscoveryAgent::finished,
                       this, &BluetoothClassicWorker::_onClassicServiceDiscoveryFinished);
        (void) connect(_classicDiscovery.data(), &QBluetoothServiceDiscoveryAgent::canceled,
                       this, &BluetoothClassicWorker::_onClassicServiceDiscoveryCanceled);
        (void) connect(_classicDiscovery.data(), &QBluetoothServiceDiscoveryAgent::errorOccurred,
                       this, &BluetoothClassicWorker::_onClassicServiceDiscoveryError);
    }

    qCDebug(BluetoothClassicWorkerLog) << "Starting classic service discovery on" << _device.name();
    _classicDiscoveredService = QBluetoothServiceInfo();
    _classicDiscovery->clear();
    _classicDiscovery->setUuidFilter(SPP_UUID);

    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->start();
    }

#if defined(Q_OS_MACOS)
    _classicDiscovery->start(QBluetoothServiceDiscoveryAgent::MinimalDiscovery);
#else
    _classicDiscovery->start(QBluetoothServiceDiscoveryAgent::FullDiscovery);
#endif
}

void BluetoothClassicWorker::_onClassicServiceDiscovered(const QBluetoothServiceInfo &serviceInfo)
{
    qCDebug(BluetoothClassicWorkerLog) << "Classic service discovered: UUIDs=" << serviceInfo.serviceClassUuids()
                              << "RFCOMM channel=" << serviceInfo.serverChannel()
                              << "L2CAP PSM=" << serviceInfo.protocolServiceMultiplexer();

    const QList<QBluetoothUuid> serviceUuids = serviceInfo.serviceClassUuids();
    const bool isSerial = serviceInfo.serviceUuid() == SPP_UUID || serviceUuids.contains(SPP_UUID);
#if defined(Q_OS_MACOS)
    // Connecting through the cached record needs its real channel. Other Qt backends can report a
    // placeholder channel of 0 and resolve the service themselves when connecting.
    const bool hasUsableChannel = serviceInfo.serverChannel() > 0;
#else
    const bool hasUsableChannel = true;
#endif

    if (hasUsableChannel && isSerial) {
        _classicDiscoveredService = serviceInfo;
    }
}

void BluetoothClassicWorker::_onClassicServiceDiscoveryFinished()
{
    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->stop();
    }

    if (!_connectionPending) {
        return;
    }

    if (!_classicDiscoveredService.isValid()) {
        qCWarning(BluetoothClassicWorkerLog) << "No suitable classic service found";
        if (!_classicDiscovery || _classicDiscovery->error() == QBluetoothServiceDiscoveryAgent::NoError) {
            emit errorOccurred(tr("No RFCOMM service found for this device"));
        }
        _finishConnectionAttempt();
        return;
    }

    if (!_socket) {
        _setupClassicSocket();
    }

    qCDebug(BluetoothClassicWorkerLog) << "Connecting using discovered service";
    _socket->connectToService(_classicDiscoveredService);
}

void BluetoothClassicWorker::_onClassicServiceDiscoveryCanceled()
{
    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->stop();
    }

    qCDebug(BluetoothClassicWorkerLog) << "Classic service discovery canceled";
    _finishConnectionAttempt();
}

void BluetoothClassicWorker::_onClassicServiceDiscoveryError(QBluetoothServiceDiscoveryAgent::Error error)
{
    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->stop();
    }

    const QString e = _classicDiscovery ? _classicDiscovery->errorString() : tr("Service discovery error: %1").arg(error);
    qCWarning(BluetoothClassicWorkerLog) << "Service discovery error:" << e;
    emit errorOccurred(e);
    _finishConnectionAttempt();
}

void BluetoothClassicWorker::_finishConnectionAttempt()
{
    if (!_connectionPending || _connected.load()) {
        return;
    }
    _connectionPending = false;
    if (_serviceDiscoveryTimer) {
        _serviceDiscoveryTimer->stop();
    }
    emit disconnected();
}
