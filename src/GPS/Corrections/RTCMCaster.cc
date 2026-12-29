#include "RTCMCaster.h"

#include <algorithm>
#include <utility>

#include <QtNetwork/QHostAddress>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include "QGCLoggingCategory.h"
#include "QGCNetworkHelper.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(RTCMCasterLog, "GPS.Corrections.RTCMCaster")

namespace {

constexpr QByteArrayView CASTER_HEADER_END("\r\n\r\n");

struct CasterRequest
{
    bool valid = false;
    bool version2 = false;
    QByteArray mountpoint;
    QByteArray userAgent;
    QByteArray authorization;
};

CasterRequest parseCasterRequest(const QByteArray& header)
{
    const QList<QByteArray> lines = header.split('\n');
    const QList<QByteArray> request = lines.first().trimmed().split(' ');
    if (request.size() != 3 || request.at(0) != "GET" || !request.at(1).startsWith('/') || !request.at(2).startsWith("HTTP/1.")) {
        return {};
    }
    CasterRequest result;
    result.valid = true;
    result.mountpoint = request.at(1).sliced(1);
    const QList<QByteArray> fields = lines.sliced(1);
    for (const QByteArray& line : fields) {
        const qsizetype colon = line.indexOf(':');
        if (colon < 0) {
            continue;
        }
        const QByteArray name = line.first(colon).trimmed().toLower();
        const QByteArray value = line.sliced(colon + 1).trimmed();
        if (name == "ntrip-version") {
            result.version2 = value.compare("Ntrip/2.0", Qt::CaseInsensitive) == 0;
        } else if (name == "user-agent") {
            result.userAgent = value;
        } else if (name == "authorization") {
            result.authorization = value;
        }
    }
    return result;
}

bool passwordMatches(const QByteArray& authorization, const QString& password)
{
    static constexpr QByteArrayView scheme("Basic ");
    if (authorization.first((std::min) (authorization.size(), scheme.size())).compare(scheme, Qt::CaseInsensitive) != 0) {
        return false;
    }
    const QByteArray credentials = QByteArray::fromBase64(authorization.sliced(scheme.size()).trimmed());
    const qsizetype colon = credentials.indexOf(':');
    return colon >= 0 && credentials.sliced(colon + 1) == password.toUtf8();
}

QByteArray casterResponse(const QByteArray& status, const QByteArray& fields, const QByteArray& body)
{
    return status + "\r\nServer: NTRIP QGroundControl\r\n" + fields + "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
}

QByteArray sourceTable(bool version2)
{
    // Position 0, 0 is how casters list a mountpoint without one.
    const QByteArray body = QByteArray("STR;") + RTCMCaster::MOUNTPOINT + ";QGroundControl;RTCM 3;;;;;;0.00;0.00;0;0;QGroundControl;none;B;N;;\r\nENDSOURCETABLE\r\n";
    return version2 ? casterResponse("HTTP/1.1 200 OK", "Ntrip-Version: Ntrip/2.0\r\nContent-Type: gnss/sourcetable\r\n", body)
                    : casterResponse("SOURCETABLE 200 OK", "Content-Type: text/plain\r\n", body);
}

}  // namespace

RTCMCaster::RTCMCaster(QObject* parent, RuntimeScheduler* scheduler)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _timeoutTask(_scheduler, this)
{
    qCDebug(RTCMCasterLog) << this;
}

RTCMCaster::~RTCMCaster()
{
    qCDebug(RTCMCasterLog) << this;
    blockSignals(true);
    stop();
}

bool RTCMCaster::start(quint16 port, const QString& password, QString* errorString)
{
    stop();
    auto* const server = new QTcpServer(this);
    // A SOCKS system proxy would take over the local port.
    server->setProxy(QNetworkProxy::NoProxy);
    if (!server->listen(QHostAddress::Any, port)) {
        if (errorString) {
            *errorString = server->errorString();
        }
        delete server;
        return false;
    }
    _server = server;
    _password = password;
    connect(server, &QTcpServer::newConnection, this, &RTCMCaster::_accept);
    (void) _timeoutTask.scheduleRepeating(std::chrono::seconds(1), [this]() { _dropLateClients(); });
    qCDebug(RTCMCasterLog) << "Listening on TCP port" << server->serverPort();
    return true;
}

void RTCMCaster::stop()
{
    _timeoutTask.cancel();
    const bool hadClients = clientCount() > 0;
    const auto clients = std::exchange(_clients, {});
    for (auto client = clients.cbegin(); client != clients.cend(); ++client) {
        QTcpSocket* const socket = client.key();
        (void) disconnect(socket, nullptr, this, nullptr);
        socket->abort();
        socket->deleteLater();
    }
    if (QTcpServer* const server = std::exchange(_server, nullptr)) {
        (void) disconnect(server, nullptr, this, nullptr);
        server->close();
        server->deleteLater();
    }
    if (hadClients) {
        emit clientCountChanged();
    }
}

quint16 RTCMCaster::port() const
{
    return _server ? _server->serverPort() : 0;
}

int RTCMCaster::clientCount() const
{
    return static_cast<int>(std::ranges::count_if(_clients, &Client::streaming));
}

void RTCMCaster::send(const QByteArray& frame)
{
    // Dropping a client removes it from _clients.
    const QList<QTcpSocket*> sockets = _clients.keys();
    for (QTcpSocket* const socket : sockets) {
        if (!_clients.value(socket).streaming) {
            continue;
        }
        if (socket->bytesToWrite() + frame.size() > MAX_PENDING_BYTES) {
            qCWarning(RTCMCasterLog) << "Disconnecting a client that is too slow for the corrections";
            socket->abort();
        } else {
            (void) socket->write(frame);
        }
    }
}

void RTCMCaster::_accept()
{
    while (QTcpSocket* const socket = _server ? _server->nextPendingConnection() : nullptr) {
        if (_clients.size() >= MAX_CLIENTS) {
            qCDebug(RTCMCasterLog) << "Refusing a client: too many connections";
            socket->abort();
            socket->deleteLater();
            continue;
        }
        socket->setReadBufferSize(MAX_REQUEST_BYTES);
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        // Notices a client that vanished while there are no corrections to send.
        QGCNetworkHelper::enableTcpKeepAlive(*socket);
        _clients.insert(socket, {.request = {}, .acceptedAtMs = _scheduler->nowMs()});
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { _read(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket]() { _remove(socket); });
        _read(socket);
    }
}

void RTCMCaster::_read(QTcpSocket* socket)
{
    const auto client = _clients.find(socket);
    if (client == _clients.end()) {
        return;
    }
    const QByteArray data = socket->readAll();
    // Position reports that follow the request are not needed: there is only one stream.
    if (client->answered) {
        return;
    }
    client->request += data;
    if (client->request.contains(CASTER_HEADER_END) || client->request.size() >= MAX_REQUEST_BYTES) {
        _answer(socket, *client);
    }
}

void RTCMCaster::_answer(QTcpSocket* socket, Client& client)
{
    client.answered = true;
    const QByteArray received = std::exchange(client.request, {});
    const qsizetype end = received.indexOf(CASTER_HEADER_END);
    const CasterRequest request = end >= 0 ? parseCasterRequest(received.first(end)) : CasterRequest{};
    // Only the QGC on this computer connects over loopback, whose two ends can have different addresses, or from the
    // address it connects to. Taking its own stream would send the same corrections round in a loop.
    const bool sameHost = socket->peerAddress().isLoopback() || socket->peerAddress() == socket->localAddress();
    const bool ownClient = sameHost && request.userAgent.endsWith(QGCNetworkHelper::defaultUserAgent().toLatin1());

    QByteArray response;
    if (!request.valid) {
        response = casterResponse("HTTP/1.1 400 Bad Request", {}, {});
    } else if (ownClient) {
        response = casterResponse("HTTP/1.1 403 Forbidden", "Content-Type: text/plain; charset=utf-8\r\n", tr("This is QGroundControl's own caster").toUtf8());
    } else if (request.mountpoint == MOUNTPOINT) {
        if (passwordMatches(request.authorization, _password)) {
            client.streaming = true;
            response = request.version2
                ? QByteArray(
                      "HTTP/1.1 200 OK\r\nNtrip-Version: Ntrip/2.0\r\nServer: NTRIP QGroundControl\r\nContent-Type: gnss/data\r\n"
                      "Cache-Control: no-store\r\nConnection: close\r\n\r\n")
                : QByteArray("ICY 200 OK\r\n\r\n");
        } else {
            response = casterResponse("HTTP/1.1 401 Unauthorized", "WWW-Authenticate: Basic realm=\"QGC\"\r\n", {});
        }
    } else if (request.version2 && !request.mountpoint.isEmpty()) {
        response = casterResponse("HTTP/1.1 404 Not Found", {}, {});
    } else {
        // Version 1 also answers an unknown mountpoint with the source table.
        response = sourceTable(request.version2);
    }

    const bool streaming = client.streaming;
    (void) socket->write(response);
    if (streaming) {
        qCDebug(RTCMCasterLog) << "Client connected:" << socket->peerAddress();
        emit clientCountChanged();
    } else {
        socket->disconnectFromHost();
    }
}

void RTCMCaster::_remove(QTcpSocket* socket)
{
    const Client client = _clients.take(socket);
    socket->deleteLater();
    if (client.streaming) {
        qCDebug(RTCMCasterLog) << "Client disconnected:" << socket->peerAddress();
        emit clientCountChanged();
    }
}

void RTCMCaster::_dropLateClients()
{
    const qint64 now = _scheduler->nowMs();
    const QList<QTcpSocket*> sockets = _clients.keys();
    for (QTcpSocket* const socket : sockets) {
        const Client client = _clients.value(socket);
        if (!client.streaming && std::chrono::milliseconds(now - client.acceptedAtMs) >= REQUEST_TIMEOUT) {
            socket->abort();
        }
    }
}
