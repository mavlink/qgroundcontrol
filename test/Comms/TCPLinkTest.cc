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

void TCPLinkTest::_reportsUnsentBytes()
{
    ConnectedWorker connection;
    QVERIFY(connection.worker.isConnected() && connection.peer);
    // The peer stops reading, so its receive buffer and the send buffer fill up. That takes small writes, as MAVLink
    // sends them: Windows accepts a single write of any size.
    connection.peer->setReadBufferSize(1);
    const QByteArray data(16 * 1024, 'x');
    int accepted = 0;
    connect(
        &connection.worker, &TCPWorker::dataSent, this,
        [&] {
            ++accepted;
            QCOMPARE(connection.worker.bytesToWrite(), connection.socket()->bytesToWrite());
        },
        Qt::DirectConnection);
    const auto passedOn = [&] { return connection.worker.bytesToWrite() == 0; };
    int writes = 0;
    do {
        connection.worker.postData(data);
        QCOMPARE(connection.worker.bytesToWrite(), data.size());
    } while (QTest::qWaitFor(passedOn, 200) && ++writes < 1000);
    QVERIFY(!passedOn());
    QVERIFY(accepted > 0);

    (void) connect(connection.peer.get(), &QTcpSocket::readyRead, connection.peer.get(), [peer = connection.peer.get()] { (void) peer->readAll(); });
    connection.peer->setReadBufferSize(0);
    (void) connection.peer->readAll();
    QTRY_COMPARE_WITH_TIMEOUT(connection.worker.bytesToWrite(), 0, TestTimeout::longMs());

    connection.worker.writeData(data);
    QVERIFY(connection.worker.bytesToWrite() > 0);
    connection.socket()->abort();
    QVERIFY(!connection.worker.isConnected());
    QCOMPARE(connection.worker.bytesToWrite(), 0);
}

UT_REGISTER_TEST_LIGHTWEIGHT(TCPLinkTest)
