#pragma once

#include <functional>
#include <memory>

#include "BluetoothConfiguration.h"
#include "BluetoothWorker.h"

namespace BluetoothTest {

/// What the Bluetooth end of a session asked of its worker, which the test reads after the worker is gone.
struct BluetoothWorkerRecord
{
    QBluetoothDeviceInfo device;
    int connects = 0;
    int disconnects = 0;
    QByteArray written;
};

/// A worker of the application's Bluetooth links without a socket: the test tells how its connection goes, as the
/// classic worker reports it, and reads what it was asked.
class ScriptedBluetoothWorker : public BluetoothWorker
{
public:
    /// Created as the application's workers are: from a link configuration that selects @a device.
    static ScriptedBluetoothWorker* create(const QBluetoothDeviceInfo& device, QObject* parent)
    {
        BluetoothConfiguration configuration(device.name());
        configuration.setDeviceInfo(device);
        return new ScriptedBluetoothWorker(&configuration, parent);
    }

    const std::shared_ptr<BluetoothWorkerRecord> record = std::make_shared<BluetoothWorkerRecord>();
    /// Called for each write instead of reporting it sent.
    std::function<void(const QByteArray&)> onWrite;
    /// Called when the worker is asked to connect.
    std::function<void()> onConnect;

    /// The connection the worker was asked for comes up.
    void accept()
    {
        _connected = true;
        emit connected();
    }

    /// The connection cannot be made: the socket's error, then disconnected(), as before the connection is up.
    void refuse(const QString& error)
    {
        emit errorOccurred(error);
        emit disconnected();
    }

    /// The receiver sends @a data.
    void receive(const QByteArray& data) { emit dataReceived(data); }

    /// Reports @a data as taken by the socket.
    void sent(const QByteArray& data) { emit dataSent(data); }

    /// The connection is lost: the socket's error, then its disconnection.
    void lose(const QString& error)
    {
        emit errorOccurred(error);
        _connected = false;
        emit disconnected();
    }

    void retry() { _reconnectTimeout(); }
    QTimer* reconnectTimer() const { return _reconnectTimer; }
    QTimer* discoveryTimer() const { return _serviceDiscoveryTimer; }
    int reconnectAttempts() const { return _reconnectAttempts; }

protected:
    void onConnectLink() override
    {
        ++record->connects;
        if (onConnect) {
            onConnect();
        }
    }

    void onDisconnectLink() override
    {
        ++record->disconnects;
        _connected = false;
    }

    void onWriteData(const QByteArray& data) override
    {
        record->written += data;
        if (onWrite) {
            onWrite(data);
        } else {
            emit dataSent(data);
        }
    }

    void onServiceDiscoveryTimeout() override {}

    void onResetAfterConsecutiveFailures() override {}

private:
    ScriptedBluetoothWorker(const BluetoothConfiguration* configuration, QObject* parent)
        : BluetoothWorker(configuration, parent)
    {
        record->device = _device;
    }
};

}  // namespace BluetoothTest
