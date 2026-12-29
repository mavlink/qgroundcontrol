#include "UDPLink.h"

#include <QtCore/QThread>
#include <QtNetwork/QHostInfo>
#include <QtNetwork/QNetworkDatagram>
#include <QtNetwork/QNetworkInterface>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QUdpSocket>

#include "AutoConnectSettings.h"
#include "QGCLoggingCategory.h"
#include "QGCNetworkHelper.h"
#include "SettingsManager.h"
#include "UdpPeer.h"

QGC_LOGGING_CATEGORY(UDPLinkLog, "Comms.UDPLink")

namespace {

constexpr int BUFFER_TRIGGER_SIZE = 10 * 1024;
constexpr int RECEIVE_TIME_LIMIT_MS = 50;

bool containsTarget(const QList<std::shared_ptr<UDPClient>>& list, const QHostAddress& address, quint16 port)
{
    for (const std::shared_ptr<UDPClient>& target : list) {
        if ((target->address == address) && (target->port == port)) {
            return true;
        }
    }

    return false;
}

bool containsHost(const QList<std::shared_ptr<UDPClient>>& list, const QString& hostname, quint16 port)
{
    for (const std::shared_ptr<UDPClient>& target : list) {
        if ((target->hostname == hostname) && (target->port == port)) {
            return true;
        }
    }

    return false;
}

}  // namespace

/*===========================================================================*/

UDPConfiguration::UDPConfiguration(const QString& name, QObject* parent)
    : LinkConfiguration(name, parent)
{}

UDPConfiguration::UDPConfiguration(const UDPConfiguration* source, QObject* parent)
    : LinkConfiguration(source, parent)
{
    qCDebug(UDPLinkLog) << this;

    UDPConfiguration::copyFrom(source);
}

UDPConfiguration::~UDPConfiguration()
{
    _targetHosts.clear();

    qCDebug(UDPLinkLog) << this;
}

void UDPConfiguration::copyFrom(const LinkConfiguration* source)
{
    const UDPConfiguration* udpSource = qobject_cast<const UDPConfiguration*>(source);
    if (!udpSource) {
        qCWarning(UDPLinkLog) << "Invalid source configuration type";
        return;
    }

    LinkConfiguration::copyFrom(source);

    setLocalPort(udpSource->localPort());
    setRequireResolvedHosts(udpSource->requireResolvedHosts());
    _targetHosts.clear();

    for (const std::shared_ptr<UDPClient>& target : udpSource->targetHosts()) {
        if (!containsHost(_targetHosts, target->hostname, target->port)) {
            _targetHosts.append(std::make_shared<UDPClient>(target.get()));
        }
    }

    _updateHostList();
}

void UDPConfiguration::loadSettings(QSettings& settings, const QString& root)
{
    settings.beginGroup(root);

    setLocalPort(static_cast<quint16>(settings.value("port", SettingsManager::instance()->autoConnectSettings()->udpListenPort()->rawValue().toUInt()).toUInt()));

    _targetHosts.clear();
    const qsizetype hostCount = settings.value("hostCount", 0).toUInt();
    for (qsizetype i = 0; i < hostCount; i++) {
        const QString hkey = QStringLiteral("host%1").arg(i);
        const QString pkey = QStringLiteral("port%1").arg(i);
        if (settings.contains(hkey) && settings.contains(pkey)) {
            addHost(settings.value(hkey).toString(), settings.value(pkey).toUInt());
        }
    }

    _updateHostList();

    settings.endGroup();
}

void UDPConfiguration::saveSettings(QSettings& settings, const QString& root) const
{
    settings.beginGroup(root);

    settings.setValue(QStringLiteral("hostCount"), _targetHosts.size());
    settings.setValue(QStringLiteral("port"), _localPort);

    for (qsizetype i = 0; i < _targetHosts.size(); i++) {
        const std::shared_ptr<UDPClient> target = _targetHosts.at(i);
        const QString hkey = QStringLiteral("host%1").arg(i);
        const QString hostValue = target->hostname.isEmpty() ? target->address.toString() : target->hostname;
        settings.setValue(hkey, hostValue);
        const QString pkey = QStringLiteral("port%1").arg(i);
        settings.setValue(pkey, target->port);
    }

    settings.endGroup();
}

void UDPConfiguration::addHost(const QString& host)
{
    if (host.contains(":")) {
        const QStringList hostInfo = host.split(":");
        if (hostInfo.size() != 2) {
            qCWarning(UDPLinkLog) << "Invalid host format:" << host;
            return;
        }

        const QString address = hostInfo.constFirst();
        const quint16 port = hostInfo.constLast().toUInt();

        addHost(address, port);
    } else {
        addHost(host, _localPort);
    }
}

void UDPConfiguration::addHost(const QString& host, quint16 port)
{
    const QString cleanHost = host.trimmed();
    if (cleanHost.isEmpty()) {
        return;
    }

    if (containsHost(_targetHosts, cleanHost, port)) {
        return;
    }

    // Hostnames stay unresolved (null address) until resolveHosts() on connect; DNS lookup blocks.
    const QHostAddress address(cleanHost);

    _targetHosts.append(std::make_shared<UDPClient>(cleanHost, address, port));
    _updateHostList();
}

void UDPConfiguration::removeHost(const QString& host)
{
    if (host.contains(":")) {
        const QStringList hostInfo = host.split(":");
        if (hostInfo.size() != 2) {
            qCWarning(UDPLinkLog) << "Invalid host format:" << host;
            return;
        }

        removeHost(hostInfo.constFirst(), hostInfo.constLast().toUInt());
    } else {
        removeHost(host, _localPort);
    }
}

void UDPConfiguration::removeHost(const QString& host, quint16 port)
{
    const QString cleanHost = host.trimmed();

    for (qsizetype i = 0; i < _targetHosts.size(); ++i) {
        const std::shared_ptr<UDPClient>& target = _targetHosts[i];
        if ((target->hostname == cleanHost) && (target->port == port)) {
            _targetHosts.removeAt(i);
            _updateHostList();
            return;
        }
    }

    const QHostAddress resolved(_getIpAddress(cleanHost));
    if (!resolved.isNull()) {
        for (qsizetype i = 0; i < _targetHosts.size(); ++i) {
            const std::shared_ptr<UDPClient>& target = _targetHosts[i];
            if ((target->address == resolved) && (target->port == port)) {
                _targetHosts.removeAt(i);
                _updateHostList();
                return;
            }
        }
    }

    qCWarning(UDPLinkLog) << "Could not remove unknown host:" << host << "port:" << port;
}

void UDPConfiguration::_updateHostList()
{
    _hostList.clear();
    for (const std::shared_ptr<UDPClient>& target : _targetHosts) {
        const QString name = target->hostname.isEmpty() ? target->address.toString() : target->hostname;
        const QString host = name + ":" + QString::number(target->port);
        _hostList.append(host);
    }

    emit hostListChanged();
}

QStringList UDPConfiguration::resolveHosts() const
{
    QStringList unresolved;
    for (const std::shared_ptr<UDPClient>& target : _targetHosts) {
        if (target->hostname.isEmpty()) {
            continue;
        }

        const QString ipAdd = _getIpAddress(target->hostname);
        if (!ipAdd.isEmpty()) {
            target->address = QHostAddress(ipAdd);
        } else {
            target->address = QHostAddress();
            unresolved.append(target->hostname);
        }
    }

    return unresolved;
}

QString UDPConfiguration::_getIpAddress(const QString& address)
{
    const QHostAddress host(address);
    if (!host.isNull()) {
        return address;
    }

    const QHostInfo info = QHostInfo::fromName(address);
    if (info.error() != QHostInfo::NoError) {
        return QString();
    }

    const QList<QHostAddress> hostAddresses = info.addresses();
    for (const QHostAddress& hostAddress : hostAddresses) {
        if (hostAddress.protocol() == QAbstractSocket::NetworkLayerProtocol::IPv4Protocol) {
            return hostAddress.toString();
        }
    }

    return QString();
}

/*===========================================================================*/

const QHostAddress UDPWorker::_multicastGroup = QHostAddress(QStringLiteral("224.0.0.1"));

UDPWorker::UDPWorker(const UDPConfiguration* config, QObject* parent)
    : QObject(parent)
    , _udpConfig(config)
{
    qCDebug(UDPLinkLog) << this;
}

UDPWorker::~UDPWorker()
{
    disconnectLink();

    qCDebug(UDPLinkLog) << this;
}

bool UDPWorker::isConnected() const
{
    // Called cross-thread from UDPLink; must not touch the thread-affine _socket
    return _isConnected;
}

void UDPWorker::setupSocket()
{
    if (!_socket) {
        _socket = new QUdpSocket(this);
    }

    const QList<QHostAddress> localAddresses = QNetworkInterface::allAddresses();
    _localAddresses = QSet(localAddresses.constBegin(), localAddresses.constEnd());

    _socket->setProxy(QNetworkProxy::NoProxy);

    (void) connect(_socket, &QUdpSocket::connected, this, &UDPWorker::_onSocketConnected);
    (void) connect(_socket, &QUdpSocket::disconnected, this, &UDPWorker::_onSocketDisconnected);
    (void) connect(_socket, &QUdpSocket::readyRead, this, &UDPWorker::_onSocketReadyRead);
    (void) connect(_socket, &QUdpSocket::errorOccurred, this, &UDPWorker::_onSocketErrorOccurred);
    (void) connect(_socket, &QUdpSocket::stateChanged, this, [this](QUdpSocket::SocketState state) {
        qCDebug(UDPLinkLog) << "UDP State Changed:" << state;
        switch (state) {
        case QAbstractSocket::BoundState:
            _onSocketConnected();
            break;
        case QAbstractSocket::ClosingState:
        case QAbstractSocket::UnconnectedState:
            _onSocketDisconnected();
            break;
        default:
            break;
        }
    });

    if (UDPLinkLog().isDebugEnabled()) {
        // (void) connect(_socket, &QUdpSocket::bytesWritten, this, &UDPWorker::_onSocketBytesWritten);

        (void) QObject::connect(_socket, &QUdpSocket::hostFound, this, []() { qCDebug(UDPLinkLog) << "UDP Host Found"; });
    }
}

void UDPWorker::connectLink()
{
    if (isConnected()) {
        qCWarning(UDPLinkLog) << "Already connected to" << _udpConfig->localPort();
        return;
    }

    _errorEmitted = false;

    const QStringList unresolvedHosts = _udpConfig->resolveHosts();
    if (!unresolvedHosts.isEmpty()) {
        const QString error = tr("Could not resolve host: %1").arg(unresolvedHosts.join(QStringLiteral(", ")));
        if (_udpConfig->requireResolvedHosts()) {
            emit errorOccurred(error);
            _errorEmitted = true;
            _onSocketDisconnected();
            return;
        }
        qCWarning(UDPLinkLog) << error << "- listening without those targets";
    }

    qCDebug(UDPLinkLog) << "Attempting to bind to port:" << _udpConfig->localPort();
    const bool bindSuccess = _socket->bind(QHostAddress::AnyIPv4, _udpConfig->localPort(), QAbstractSocket::ReuseAddressHint | QAbstractSocket::ShareAddress);
    if (!bindSuccess) {
        qCWarning(UDPLinkLog) << "Failed to bind UDP socket to port" << _udpConfig->localPort();

        if (!_errorEmitted) {
            emit errorOccurred(tr("Failed to bind UDP socket to port"));
            _errorEmitted = true;
        }

        _onSocketDisconnected();
        return;
    }

    qCDebug(UDPLinkLog) << "Attempting to join multicast group:" << _multicastGroup.toString();
    const bool joinSuccess = _socket->joinMulticastGroup(_multicastGroup);
    if (!joinSuccess) {
        qCWarning(UDPLinkLog) << "Failed to join multicast group" << _multicastGroup.toString();
    }
}

void UDPWorker::disconnectLink()
{
    if (!isConnected()) {
        qCDebug(UDPLinkLog) << "Already disconnected";
        return;
    }

    qCDebug(UDPLinkLog) << "Disconnecting UDP link";

    (void) _socket->leaveMulticastGroup(_multicastGroup);
    _socket->close();

    QGCMutexLocker locker(_sessionTargetsMutex);
    _sessionTargets.clear();
}

void UDPWorker::writeData(const QByteArray& data)
{
    if (!isConnected()) {
        emit errorOccurred(tr("Could Not Send Data - Link is Disconnected!"));
        return;
    }

    QGCMutexLocker locker(_sessionTargetsMutex);

    // Send to all manually targeted systems
    for (const std::shared_ptr<UDPClient>& target : _udpConfig->targetHosts()) {
        if (target->address.isNull()) {
            continue;
        }
        if (!containsTarget(_sessionTargets, target->address, target->port)) {
            if (_socket->writeDatagram(data, target->address, target->port) < 0) {
                qCWarning(UDPLinkLog) << "Could Not Send Data - Write Failed!";
            }
        }
    }

    // Send to all connected systems
    for (const std::shared_ptr<UDPClient>& target : _sessionTargets) {
        if (_socket->writeDatagram(data, target->address, target->port) < 0) {
            qCWarning(UDPLinkLog) << "Could Not Send Data - Write Failed!";
        }
    }

    locker.unlock();

    emit dataSent(data);
}

void UDPWorker::_onSocketConnected()
{
    qCDebug(UDPLinkLog) << "UDP connected to" << _udpConfig->localPort();
    _isConnected = true;
    _errorEmitted = false;
    emit connected();
}

void UDPWorker::_onSocketDisconnected()
{
    qCDebug(UDPLinkLog) << "UDP disconnected from" << _udpConfig->localPort();
    _isConnected = false;
    _errorEmitted = false;
    emit disconnected();
}

void UDPWorker::_onSocketReadyRead()
{
    if (_drainScheduled) {
        return;
    }
    if (!isConnected()) {
        emit errorOccurred(tr("Could Not Read Data - Link is Disconnected!"));
        return;
    }

    QByteArray buffer;
    buffer.reserve(BUFFER_TRIGGER_SIZE);
    QElapsedTimer timer;
    timer.start();
    // The socket stays silent until its first pending datagram is read, so read one that has no data as well
    UdpDrainBudget budget;
    while (budget.available() && _socket->hasPendingDatagrams()) {
        const QNetworkDatagram datagramIn = _socket->receiveDatagram();
        budget.consume(datagramIn.data().size());
        if (datagramIn.isNull() || datagramIn.data().isEmpty()) {
            continue;
        }

        (void) buffer.append(datagramIn.data());

        if ((buffer.size() > BUFFER_TRIGGER_SIZE) || (timer.elapsed() > RECEIVE_TIME_LIMIT_MS)) {
            emit dataReceived(buffer);
            buffer.clear();
            (void) timer.restart();
        }

        const bool ipLocal = datagramIn.senderAddress().isLoopback() || _localAddresses.contains(datagramIn.senderAddress());
        const QHostAddress senderAddress = ipLocal ? QHostAddress(QHostAddress::SpecialAddress::LocalHost) : datagramIn.senderAddress();

        QGCMutexLocker locker(_sessionTargetsMutex);
        if (!containsTarget(_sessionTargets, senderAddress, datagramIn.senderPort())) {
            qCDebug(UDPLinkLog) << "UDP Adding target:" << senderAddress << datagramIn.senderPort();
            _sessionTargets.append(std::make_shared<UDPClient>(senderAddress, datagramIn.senderPort()));
        }
        locker.unlock();
    }

    if (!buffer.isEmpty()) {
        emit dataReceived(buffer);
    }
    // A socket with unread datagrams need not emit readyRead again. Yield to pending writes and disconnects.
    if (isConnected() && _socket->hasPendingDatagrams()) {
        _drainScheduled = true;
        (void) QMetaObject::invokeMethod(
            this,
            [this]() {
                _drainScheduled = false;
                if (isConnected()) {
                    _onSocketReadyRead();
                }
            },
            Qt::QueuedConnection);
    }
}

void UDPWorker::_onSocketBytesWritten(qint64 bytes)
{
    qCDebug(UDPLinkLog) << "Wrote" << bytes << "bytes";
}

void UDPWorker::_onSocketErrorOccurred(QUdpSocket::SocketError error)
{
    // Windows reports that nothing listens at an address sent to. The link still serves its other targets, and this
    // one once it starts.
    if (error == QUdpSocket::ConnectionRefusedError) {
        qCDebug(UDPLinkLog) << "UDP target is not listening";
        return;
    }

    const QString errorString = _socket->errorString();
    qCWarning(UDPLinkLog) << "UDP Link error:" << error << _socket->errorString();

    if (!_errorEmitted) {
        emit errorOccurred(errorString);
        _errorEmitted = true;
    }
}

/*===========================================================================*/

UDPLink::UDPLink(SharedLinkConfigurationPtr& config, QObject* parent)
    : LinkInterface(config, parent)
    , _udpConfig(qobject_cast<const UDPConfiguration*>(config.get()))
    , _worker(new UDPWorker(_udpConfig))
    , _workerThread(new QThread(this))
{
    qCDebug(UDPLinkLog) << this;

    _workerThread->setObjectName(QStringLiteral("UDP_%1").arg(_udpConfig->name()));

    _worker->moveToThread(_workerThread);

    (void) connect(_workerThread, &QThread::started, _worker, &UDPWorker::setupSocket);
    (void) connect(_workerThread, &QThread::finished, _worker, &QObject::deleteLater);

    (void) connect(_worker, &UDPWorker::connected, this, &UDPLink::_onConnected, Qt::QueuedConnection);
    (void) connect(_worker, &UDPWorker::disconnected, this, &UDPLink::_onDisconnected, Qt::QueuedConnection);
    (void) connect(_worker, &UDPWorker::errorOccurred, this, &UDPLink::_onErrorOccurred, Qt::QueuedConnection);
    (void) connect(_worker, &UDPWorker::dataReceived, this, &UDPLink::_onDataReceived, Qt::QueuedConnection);
    (void) connect(_worker, &UDPWorker::dataSent, this, &UDPLink::_onDataSent, Qt::QueuedConnection);

    _workerThread->start();
}

UDPLink::~UDPLink()
{
    if (isConnected()) {
        // Queued, not blocking: keeps a wedged worker from hanging the destructor before
        // _shutdownWorkerThread can bound the wait. If quit() beats the queued call,
        // ~UDPWorker still disconnects on thread finish.
        (void) QMetaObject::invokeMethod(_worker, "disconnectLink", Qt::QueuedConnection);
        _onDisconnected();
    }

    // No terminate: it could kill the worker while it holds _sessionTargetsMutex
    _shutdownWorkerThread(_workerThread, UDPLinkLog(), false /* allowTerminate */);

    qCDebug(UDPLinkLog) << this;
}

bool UDPLink::isConnected() const
{
    return _worker && _worker->isConnected();
}

bool UDPLink::_connect()
{
    return QMetaObject::invokeMethod(_worker, "connectLink", Qt::QueuedConnection);
}

void UDPLink::disconnect()
{
    if (isConnected()) {
        (void) QMetaObject::invokeMethod(_worker, "disconnectLink", Qt::QueuedConnection);
    }
}

void UDPLink::_onConnected()
{
    _disconnectedEmitted = false;
    emit connected();
}

void UDPLink::_onDisconnected()
{
    if (!_disconnectedEmitted.exchange(true)) {
        emit disconnected();
    }
}

void UDPLink::_onErrorOccurred(const QString& errorString)
{
    qCWarning(UDPLinkLog) << "Communication error:" << errorString;
    emit communicationError(tr("UDP Link Error"), tr("Link %1: %2").arg(_udpConfig->name(), errorString));
}

void UDPLink::_onDataReceived(const QByteArray& data)
{
    emit bytesReceived(this, data);
}

void UDPLink::_onDataSent(const QByteArray& data)
{
    emit bytesSent(this, data);
}

void UDPLink::_writeBytes(const QByteArray& bytes)
{
    (void) QMetaObject::invokeMethod(_worker, "writeData", Qt::QueuedConnection, Q_ARG(QByteArray, bytes));
}

bool UDPLink::isSecureConnection() const
{
    return QGCNetworkHelper::isNetworkEthernet();
}
