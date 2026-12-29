#pragma once

#include <atomic>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtBluetooth/QBluetoothUuid>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include "BluetoothConfiguration.h"

/// Runs one connection. Its owner decides whether to connect again after disconnected().
class BluetoothWorker : public QObject
{
    Q_OBJECT

public:
    explicit BluetoothWorker(const BluetoothConfiguration* config, QObject* parent = nullptr);
    ~BluetoothWorker() override;

    bool isConnected() const;

    static BluetoothWorker* create(const BluetoothConfiguration* config, QObject* parent = nullptr);

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& errorString);
    void dataReceived(const QByteArray& data);
    /// The socket accepted @a data.
    void dataSent(const QByteArray& data);
    /// The Classic socket passed on @a bytes of what it accepted earlier.
    void bytesWritten(qint64 bytes);
    void rssiUpdated(qint16 rssi);

public slots:
    void connectLink();
    void disconnectLink();
    void writeData(const QByteArray& data);

protected slots:
    void _serviceDiscoveryTimeout();

protected:
    virtual void onConnectLink() = 0;
    virtual void onDisconnectLink() = 0;
    virtual void onWriteData(const QByteArray& data) = 0;
    virtual void onServiceDiscoveryTimeout() = 0;

    const QBluetoothDeviceInfo _device;
    const QBluetoothUuid _serviceUuid;
    const QBluetoothUuid _readCharacteristicUuid;
    const QBluetoothUuid _writeCharacteristicUuid;

    QPointer<QTimer> _serviceDiscoveryTimer;

    std::atomic<bool> _intentionalDisconnect{false};
    std::atomic<bool> _connected{false};

    static constexpr int SERVICE_DISCOVERY_TIMEOUT_MS = 30000;
};
