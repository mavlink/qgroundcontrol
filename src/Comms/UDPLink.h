#pragma once

#include <atomic>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtNetwork/QHostAddress>

#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "QGCMutex.h"

class QUdpSocket;
class QThread;

/*===========================================================================*/

struct UDPClient
{
    UDPClient(const QHostAddress& addr, quint16 portNum)
        : address(addr)
        , port(portNum)
    {}

    UDPClient(const QString& host, const QHostAddress& addr, quint16 portNum)
        : hostname(host)
        , address(addr)
        , port(portNum)
    {}

    explicit UDPClient(const UDPClient* other)
        : hostname(other->hostname)
        , address(other->address)
        , port(other->port)
    {}

    bool operator==(const UDPClient& other) const { return ((address == other.address) && (port == other.port)); }

    UDPClient& operator=(const UDPClient& other)
    {
        hostname = other.hostname;
        address = other.address;
        port = other.port;

        return *this;
    }

    QString hostname;
    QHostAddress address;
    quint16 port = 0;
};

/*===========================================================================*/

class UDPConfiguration : public LinkConfiguration
{
    Q_OBJECT

    // clang-format off
    Q_PROPERTY(QStringList hostList  READ hostList                     NOTIFY hostListChanged)
    Q_PROPERTY(quint16     localPort READ localPort WRITE setLocalPort NOTIFY localPortChanged)
    // clang-format on

public:
    explicit UDPConfiguration(const QString& name, QObject* parent = nullptr);
    explicit UDPConfiguration(const UDPConfiguration* source, QObject* parent = nullptr);
    virtual ~UDPConfiguration();

    Q_INVOKABLE void addHost(const QString& host);
    Q_INVOKABLE void addHost(const QString& host, quint16 port);
    Q_INVOKABLE void removeHost(const QString& host);
    Q_INVOKABLE void removeHost(const QString& host, quint16 port);

    LinkType type() const override { return LinkConfiguration::TypeUdp; }
    void copyFrom(const LinkConfiguration* source) override;
    void loadSettings(QSettings& settings, const QString& root) override;
    void saveSettings(QSettings& settings, const QString& root) const override;
    QString settingsURL() const override { return QStringLiteral("UdpSettings.qml"); }
    QString settingsTitle() const override { return tr("UDP Link Settings"); }

    QStringList hostList() const { return _hostList; }
    QList<std::shared_ptr<UDPClient>> targetHosts() const { return _targetHosts; }

    /// Returns the hostnames that failed to resolve
    QStringList resolveHosts() const;

    /// When false, connect proceeds (listening) even if a target host fails to resolve
    bool requireResolvedHosts() const { return _requireResolvedHosts; }

    void setRequireResolvedHosts(bool require) { _requireResolvedHosts = require; }

    quint16 localPort() const { return _localPort; }
    void setLocalPort(quint16 port)
    {
        if (port != _localPort) {
            _localPort = port;
            emit localPortChanged();
        }
    }

signals:
    void hostListChanged();
    void localPortChanged();

private:
    void _updateHostList();

    static QString _getIpAddress(const QString& address);

    QStringList _hostList;
    QList<std::shared_ptr<UDPClient>> _targetHosts;
    quint16 _localPort = 0;
    bool _requireResolvedHosts = true;
};

/*===========================================================================*/

class UDPWorker : public QObject
{
    Q_OBJECT

public:
    explicit UDPWorker(const UDPConfiguration* config, QObject* parent = nullptr);
    virtual ~UDPWorker();

    bool isConnected() const;

public slots:
    void setupSocket();
    void connectLink();
    void disconnectLink();
    void writeData(const QByteArray& data);

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& errorString);
    void dataReceived(const QByteArray& data);
    void dataSent(const QByteArray& data);

private slots:
    void _onSocketConnected();
    void _onSocketDisconnected();
    void _onSocketReadyRead();
    void _onSocketBytesWritten(qint64 bytes);
    void _onSocketErrorOccurred(QAbstractSocket::SocketError socketError);

private:
    const UDPConfiguration* _udpConfig = nullptr;
    QUdpSocket* _socket = nullptr;
    bool _drainScheduled = false;
    QGCMutex _sessionTargetsMutex;
    QList<std::shared_ptr<UDPClient>> _sessionTargets QGC_GUARDED_BY(_sessionTargetsMutex);
    std::atomic<bool> _isConnected{false};
    bool _errorEmitted = false;
    QSet<QHostAddress> _localAddresses;

    static const QHostAddress _multicastGroup;
};

/*===========================================================================*/

class UDPLink : public LinkInterface
{
    Q_OBJECT

public:
    explicit UDPLink(SharedLinkConfigurationPtr& config, QObject* parent = nullptr);
    virtual ~UDPLink();

    bool isConnected() const override;
    void disconnect() override;
    bool isSecureConnection() const override;

protected:
    bool _connect() override;

private slots:
    void _writeBytes(const QByteArray& data) override;
    void _onConnected();
    void _onDisconnected();
    void _onErrorOccurred(const QString& errorString);
    void _onDataReceived(const QByteArray& data);
    void _onDataSent(const QByteArray& data);

private:
    const UDPConfiguration* _udpConfig = nullptr;
    UDPWorker* _worker = nullptr;
    QThread* _workerThread = nullptr;
    std::atomic<bool> _disconnectedEmitted{false};
};
