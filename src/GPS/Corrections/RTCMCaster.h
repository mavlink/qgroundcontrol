#pragma once

#include <chrono>

#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>

#include "ScheduledTask.h"

class QTcpServer;
class QTcpSocket;
class RuntimeScheduler;

/// A small NTRIP caster that serves RTCM frames as one mountpoint, to NTRIP version 1 and 2 clients that know the
/// password. Any username is accepted. The source table needs no password and does not tell where the base is.
class RTCMCaster : public QObject
{
    Q_OBJECT

public:
    static constexpr const char* MOUNTPOINT = "QGC";
    static constexpr qsizetype MAX_CLIENTS = 8;
    static constexpr qsizetype MAX_REQUEST_BYTES = qsizetype{4} * 1024;
    /// How long a client may take to send its request, or to read a response that ends the connection.
    static constexpr std::chrono::seconds REQUEST_TIMEOUT{10};
    /// A client that falls this far behind is disconnected, since late corrections are of no use.
    static constexpr qint64 MAX_PENDING_BYTES = qint64{64} * 1024;

    explicit RTCMCaster(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr);
    ~RTCMCaster() override;

    /// Listens on @a port, replacing any current listener and its clients; port zero requests an ephemeral port. When
    /// that fails, @a errorString receives the reason.
    bool start(quint16 port, const QString& password, QString* errorString = nullptr);
    void stop();

    /// Sends one frame to every client that receives the stream.
    void send(const QByteArray& frame);

    bool isListening() const { return _server != nullptr; }

    /// The port listened on, or 0.
    quint16 port() const;

    /// Clients that receive the stream.
    int clientCount() const;

signals:
    void clientCountChanged();

private:
    struct Client
    {
        QByteArray request;
        qint64 acceptedAtMs = 0;
        bool answered = false;
        bool streaming = false;
    };

    void _accept();
    void _read(QTcpSocket* socket);
    void _answer(QTcpSocket* socket, Client& client);
    void _remove(QTcpSocket* socket);
    void _dropLateClients();

    RuntimeScheduler* const _scheduler;
    ScheduledTask _timeoutTask;
    QTcpServer* _server = nullptr;
    QString _password;
    QHash<QTcpSocket*, Client> _clients;
};
