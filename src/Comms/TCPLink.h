#pragma once

#include <atomic>

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtNetwork/QAbstractSocket>

#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "PostedWrites.h"

class QTcpSocket;
class QThread;

/*===========================================================================*/

class TCPConfiguration : public LinkConfiguration
{
    Q_OBJECT

    // clang-format off
    Q_PROPERTY(QString host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(quint16 port READ port WRITE setPort NOTIFY portChanged)
    // clang-format on

public:
    explicit TCPConfiguration(const QString& name, QObject* parent = nullptr);
    explicit TCPConfiguration(const TCPConfiguration* copy, QObject* parent = nullptr);
    ~TCPConfiguration() override;

    LinkType type() const override { return LinkConfiguration::TypeTcp; }
    void copyFrom(const LinkConfiguration* source) override;
    void loadSettings(QSettings& settings, const QString& root) override;
    void saveSettings(QSettings& settings, const QString& root) const override;
    QString settingsURL() const override { return QStringLiteral("TcpSettings.qml"); }
    QString settingsTitle() const override { return tr("TCP Link Settings"); }

    QString host() const { return _host; }
    void setHost(const QString& host);
    quint16 port() const { return _port; }
    void setPort(quint16 port);

signals:
    void hostChanged();
    void portChanged();

private:
    QString _host;
    quint16 _port = 5760;
};

/*===========================================================================*/

class TCPWorker : public QObject
{
    Q_OBJECT

public:
    explicit TCPWorker(const TCPConfiguration* config, QObject* parent = nullptr);
    ~TCPWorker() override;

    bool isConnected() const;

    void postData(const QByteArray& data) { _posted.post(this, data); }
    qint64 bytesToWrite() const { return _posted.bytes() + _bytesToWrite; }

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& errorString);
    void dataReceived(const QByteArray& data);
    void dataSent(const QByteArray& data);

public slots:
    void setupSocket();
    void connectToHost();
    void disconnectFromHost();
    void writeData(const QByteArray& data);

private slots:
    void _onSocketConnected();
    void _onSocketDisconnected();
    void _onSocketReadyRead();
    void _updateBytesToWrite();
    void _onSocketErrorOccurred(QAbstractSocket::SocketError socketError);

private:
    const TCPConfiguration* _config = nullptr;
    QTcpSocket* _socket = nullptr;
    std::atomic<bool> _isConnected{false};
    std::atomic<qint64> _bytesToWrite{0};
    PostedWrites _posted;
    std::atomic<bool> _errorEmitted{false};
};

/*===========================================================================*/

class TCPLink : public LinkInterface
{
    Q_OBJECT

public:
    explicit TCPLink(SharedLinkConfigurationPtr& config, QObject* parent = nullptr);
    ~TCPLink() override;

    bool isConnected() const override;
    void disconnect() override;
    bool isSecureConnection() const override;
    qint64 bytesToWrite() const override;

private slots:
    void _writeBytes(const QByteArray& bytes) override;
    void _onConnected();
    void _onDisconnected();
    void _onErrorOccurred(const QString& errorString);
    void _onDataReceived(const QByteArray& data);
    void _onDataSent(const QByteArray& data);

private:
    bool _connect() override;

    const TCPConfiguration* _tcpConfig = nullptr;
    TCPWorker* _worker = nullptr;
    QThread* _workerThread = nullptr;
    std::atomic<bool> _disconnectedEmitted{false};
};
