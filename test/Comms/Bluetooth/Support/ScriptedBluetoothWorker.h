#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

#include "BluetoothConfiguration.h"
#include "BluetoothWorker.h"

namespace BluetoothTest {

/// What a link asked of its worker, which the test reads after the worker is gone. A link may run its worker on
/// another thread.
struct BluetoothWorkerRecord
{
    QBluetoothDeviceInfo device;
    std::atomic<int> connects = 0;
    std::atomic<int> disconnects = 0;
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
    /// Called for each write instead of sent().
    std::function<void(const QByteArray&)> onWrite;
    /// Called when the worker is asked to connect, on the worker's thread. The connection stays pending without it.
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
        _disconnected();
    }

    /// The receiver sends @a data.
    void receive(const QByteArray& data) { emit dataReceived(data); }

    /// The socket takes @a data, without having sent it yet.
    void queued(const QByteArray& data) { emit dataSent(data); }

    /// The socket takes and sends @a data.
    void sent(const QByteArray& data)
    {
        queued(data);
        emit bytesWritten(data.size());
    }

    /// The connection is lost: the socket's error, then its disconnection.
    void lose(const QString& error)
    {
        emit errorOccurred(error);
        _disconnected();
    }

protected:
    void onConnectLink() override
    {
        _attempted = true;
        ++record->connects;
        if (onConnect) {
            onConnect();
        }
    }

    void onDisconnectLink() override
    {
        ++record->disconnects;
        _disconnected();
    }

    void onWriteData(const QByteArray& data) override
    {
        record->written += data;
        if (onWrite) {
            onWrite(data);
        } else {
            sent(data);
        }
    }

    void onServiceDiscoveryTimeout() override {}

private:
    ScriptedBluetoothWorker(const BluetoothConfiguration* configuration, QObject* parent)
        : BluetoothWorker(configuration, parent)
    {
        record->device = _device;
    }

    /// Reported once per connection asked for.
    void _disconnected()
    {
        _connected = false;
        if (std::exchange(_attempted, false)) {
            emit disconnected();
        }
    }

    bool _attempted = false;
};

}  // namespace BluetoothTest
