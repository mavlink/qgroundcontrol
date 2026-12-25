#include "UdpForwarder.h"

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(UdpForwarderLog, "Utilities.UdpForwarder")

UdpForwarder::UdpForwarder(QObject* parent)
    : QObject(parent)
{}

bool UdpForwarder::configure(const QString& address, quint16 port)
{
    stop();

    const QHostAddress parsed(address);
    if (address.isEmpty() || parsed.isNull() || port == 0) {
        qCWarning(UdpForwarderLog) << "Invalid UDP forward config:" << address << port;
        return false;
    }

    _address = parsed;
    _port = port;

    qCDebug(UdpForwarderLog) << "UDP forwarding configured:" << address << ":" << port;
    return true;
}

qint64 UdpForwarder::forward(const QByteArray& data)
{
    if (!isEnabled()) {
        return 0;
    }

    const qint64 sent = _socket.writeDatagram(data, _address, _port);
    if (sent < 0) {
        // Do not warn for every frame of a stream while the destination is unreachable.
        if (_errorString.isEmpty()) {
            qCWarning(UdpForwarderLog) << "UDP forward failed:" << _socket.errorString();
        }
        _errorString = _socket.errorString();
        return 0;
    }
    _errorString.clear();
    return sent;
}

void UdpForwarder::stop()
{
    _socket.close();
    _port = 0;
    _address.clear();
    _errorString.clear();
}
