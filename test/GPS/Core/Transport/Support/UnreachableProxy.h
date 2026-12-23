#pragma once

#include <QtNetwork/QNetworkProxy>

namespace GPSTest {

/// Makes a SOCKS proxy that cannot be reached the application's proxy, as the system's settings can.
class UnreachableProxy
{
public:
    UnreachableProxy()
        : _previous(QNetworkProxy::applicationProxy())
    {
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::Socks5Proxy, QStringLiteral("127.0.0.1"), 1));
    }

    ~UnreachableProxy() { QNetworkProxy::setApplicationProxy(_previous); }

    Q_DISABLE_COPY_MOVE(UnreachableProxy)

private:
    QNetworkProxy _previous;
};

}  // namespace GPSTest
