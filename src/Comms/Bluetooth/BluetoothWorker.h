#pragma once

#include <atomic>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtBluetooth/QBluetoothUuid>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include "BluetoothConfiguration.h"
#include "PostedWrites.h"

/// Runs one connection. Its owner decides whether to connect again after disconnected().
class BluetoothWorker : public QObject
{
    Q_OBJECT

public:
    explicit BluetoothWorker(const BluetoothConfiguration* config, QObject* parent = nullptr);
    ~BluetoothWorker() override;

    bool isConnected() const;

    /// Runs writeData() on the worker's thread. Thread safe.
    void postData(const QByteArray& data) { _posted.post(this, data); }

    /// Data posted or accepted but not yet passed on to the device. Thread safe.
    qint64 bytesToWrite() const { return _posted.bytes() + _bytesToWrite; }

    static BluetoothWorker* create(const BluetoothConfiguration* config, QObject* parent = nullptr);

    /// Whether workers of @a mode only work on the application's thread. Others should have their own, as Qt's Android
    /// sockets block while the device takes no data.
    static constexpr bool needsApplicationThread(BluetoothConfiguration::BluetoothMode mode)
    {
#ifdef Q_OS_MACOS
        // Qt's IOBluetooth (Classic) backend requires a CFRunLoop, which ordinary QThreads lack.
        // CoreBluetooth (BLE) dispatches on its own queue.
        return mode == BluetoothConfiguration::BluetoothMode::ModeClassic;
#else
        Q_UNUSED(mode)
        return false;
#endif
    }

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& errorString);
    void dataReceived(const QByteArray& data);
    /// The socket accepted @a data.
    void dataSent(const QByteArray& data);
    /// The Classic socket passed on @a bytes of what it accepted earlier.
    void bytesWritten(qint64 bytes);
    /// The write expired before the socket could accept it.
    void writeExpired(qint64 bytes);
    void rssiUpdated(qint16 rssi);

public slots:
    void connectLink();
    void disconnectLink();
    void writeData(const QByteArray& data, QDeadlineTimer deadline = QDeadlineTimer(QDeadlineTimer::Forever));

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
    std::atomic<qint64> _bytesToWrite{0};
    PostedWrites _posted;

    static constexpr int SERVICE_DISCOVERY_TIMEOUT_MS = 30000;
};
