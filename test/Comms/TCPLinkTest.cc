#include "TCPLinkTest.h"

#include <memory>

#include <QtNetwork/QHostAddress>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include "TCPLink.h"

namespace {

/// A worker connected to a server on this computer, both on the calling thread.
class ConnectedWorker
{
public:
    ConnectedWorker()
    {
        if (!_server.listen(QHostAddress::LocalHost)) {
            return;
        }
        _config.setHost(_server.serverAddress().toString());
        _config.setPort(_server.serverPort());
        worker.setupSocket();
        worker.connectToHost();
        if (_server.waitForNewConnection(TestTimeout::mediumMs())) {
            peer.reset(_server.nextPendingConnection());
        }
    }

    QTcpSocket* socket() const { return worker.findChild<QTcpSocket*>(); }

private:
    QTcpServer _server;
    TCPConfiguration _config{QStringLiteral("Local server")};

public:
    TCPWorker worker{&_config};
    std::unique_ptr<QTcpSocket> peer;
};

}  // namespace

void TCPLinkTest::_socketOptions()
{
    const ConnectedWorker connection;
    QVERIFY(connection.worker.isConnected() && connection.peer);
    auto* const socket = connection.socket();
    QVERIFY(socket);
    // An enabled option reads as any value but 0: macOS returns the flag's bit
    QVERIFY(socket->socketOption(QAbstractSocket::LowDelayOption).toInt() != 0);
    QVERIFY(socket->socketOption(QAbstractSocket::KeepAliveOption).toInt() != 0);
#ifdef Q_OS_LINUX
    QCOMPARE(socket->socketOption(QAbstractSocket::KeepAliveIdleOption).toInt(), 30);
    QCOMPARE(socket->socketOption(QAbstractSocket::TypeOfServiceOption).toInt(), 32);
#endif
    QCOMPARE(socket->proxy().type(), QNetworkProxy::NoProxy);
}

UT_REGISTER_TEST_LIGHTWEIGHT(TCPLinkTest)
