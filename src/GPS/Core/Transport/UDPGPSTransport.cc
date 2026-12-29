#include "UDPGPSTransport.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include <QtNetwork/QNetworkDatagram>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QUdpSocket>

#include "QGCLoggingCategory.h"
#include "UdpPeer.h"

QGC_LOGGING_CATEGORY(UDPGPSTransportLog, "GPS.Transport.UDPGPSTransport")

UDPGPSTransport::UDPGPSTransport(quint16 port, GPSCancelToken cancelToken, std::chrono::milliseconds peerIdleTimeout)
    : GPSDeviceTransport(std::move(cancelToken))
    , _port(port)
    , _peerIdleTimeout(peerIdleTimeout)
{}

UDPGPSTransport::~UDPGPSTransport() = default;

GPSOpenResult UDPGPSTransport::open()
{
    if (isCancelled()) {
        return {GPSOpenStatus::Cancelled};
    }
    _socket = std::make_unique<QUdpSocket>();
    // A SOCKS system proxy would take over the local port.
    _socket->setProxy(QNetworkProxy::NoProxy);
    if (!_socket->bind(QHostAddress::Any, _port)) {
        qCWarning(UDPGPSTransportLog) << "Cannot listen for receiver data on UDP port" << _port << _socket->errorString();
        return {GPSOpenStatus::Error, _socket->errorString()};
    }
    (void) QObject::connect(_socket.get(), &QUdpSocket::readyRead, _socket.get(), [this] { _observeDatagrams(); });
    return {GPSOpenStatus::Opened};
}

bool UDPGPSTransport::fatalError() const
{
    return !_socket || _socket->state() != QAbstractSocket::BoundState;
}

QIODevice* UDPGPSTransport::device() const
{
    return _socket.get();
}

bool UDPGPSTransport::_observeDatagrams()
{
    // Qt exposes no per-datagram receipt. Keep the first observation across drain budgets until the socket empties.
    if (!_socket->hasPendingDatagrams()) {
        _pendingSinceUs = 0;
        return false;
    }
    if (!_pendingSinceUs) {
        _pendingSinceUs = ReadTimestamp::nowUs();
    }
    return true;
}

bool UDPGPSTransport::waitReadable(QDeadlineTimer deadline)
{
    bool available = _observeDatagrams();
    if (!_pending.isEmpty()) {
        return !isCancelled();
    }
    // Empty and unselected datagrams count against the same budget, even across socket wakeups.
    UdpDrainBudget budget;
    while (budget.available() && !isCancelled()) {
        if (!available && (!_pending.isEmpty() || !waitForDevice([this] { return _observeDatagrams(); }, deadline))) {
            break;
        }
        const auto receivedAtUs = _pendingSinceUs;
        const QNetworkDatagram datagram = _socket->receiveDatagram();
        available = _observeDatagrams();
        if (!datagram.isValid()) {
            break;
        }
        const QByteArray data = datagram.data();
        budget.consume(data.size());
        if (data.isEmpty()) {
            continue;
        }
        // The dual-stack socket may report an IPv4 sender as an IPv4-mapped IPv6 address.
        const bool selected = _peerPort != 0 && datagram.senderPort() == _peerPort && datagram.senderAddress().isEqual(_peerAddress, QHostAddress::TolerantConversion);
        if (!selected) {
            if (_peerPort != 0 && MonotonicClock::fresh(_peerLastUs, receivedAtUs, _peerIdleTimeout)) {
                continue;
            }
            qCDebug(UDPGPSTransportLog) << "Receiving from UDP sender" << datagram.senderAddress() << datagram.senderPort();
            _discontinuity = _peerPort != 0;
            _peerAddress = datagram.senderAddress();
            _peerPort = static_cast<quint16>(datagram.senderPort());
            // A replaced sender's partial sentence must not join the new stream.
            _pending.clear();
            _receipts.clear();
        }
        _peerLastUs = receivedAtUs;
        _pending.append(data);
        _receipts.record(_pending.size(), receivedAtUs);
        if (const qsizetype excess = _pending.size() - READ_BUFFER_BYTES; excess > 0) {
            _pending.remove(0, excess);
            _receipts.consume(excess);
            _discontinuity = true;
            qCWarning(UDPGPSTransportLog) << "Receiver input outran the decoder; dropped the oldest" << excess << "bytes";
        }
    }
    return !isCancelled() && !_pending.isEmpty();
}

GPSReadResult UDPGPSTransport::take(std::span<uint8_t> buffer)
{
    const auto taken = _receipts.readSize(static_cast<qint64>(buffer.size()));
    std::memcpy(buffer.data(), _pending.constData(), static_cast<size_t>(taken));
    _pending.remove(0, taken);
    return {.status = GPSReadStatus::Data, .bytesRead = static_cast<int>(taken), .receivedAtUs = _receipts.consume(taken), .discontinuity = std::exchange(_discontinuity, false)};
}

GPSWriteResult UDPGPSTransport::writeData(QByteArrayView, QDeadlineTimer)
{
    return {GPSWriteStatus::Unsupported};
}
