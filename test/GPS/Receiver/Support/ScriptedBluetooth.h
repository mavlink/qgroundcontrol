#pragma once

#include <functional>
#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

#include "Bluetooth/Support/ScriptedBluetoothWorker.h"
#include "GPSBluetoothDiscovery.h"
#include "GPSBluetoothLink.h"
#include "GPSReceiverBluetooth.h"

/// A Bluetooth platform without a radio, for the suites of the receiver and its settings: scripted workers, a
/// permission the test gives, and a device discovery the test fills.
namespace GPSTest {

using BluetoothTest::BluetoothWorkerRecord;
using BluetoothTest::ScriptedBluetoothWorker;

/// The device discovery of the receiver's Bluetooth device picker, as the test fills it.
class ScriptedBluetoothDiscovery final : public GPSBluetoothDiscovery
{
public:
    explicit ScriptedBluetoothDiscovery(QObject* parent)
        : GPSBluetoothDiscovery(parent)
    {}

    bool scanning() const override { return _scanning; }

    bool scanCompleted() const override { return _completed; }

    void startScan() override
    {
        ++scans;
        _completed = false;
        _found.clear();
        setFound(_found);
        _scanning = true;
        emit scanningChanged();
    }

    void stopScan() override
    {
        if (std::exchange(_scanning, false)) {
            emit scanningChanged();
        }
    }

    /// The scan finds the device @a name at @a address.
    void find(const QString& name, const QString& address)
    {
        _found.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("address"), address}});
        setFound(_found);
    }

    void finish()
    {
        _completed = true;
        stopScan();
    }

    void remove(const QString& address)
    {
        _found.removeIf([&](const QVariant& device) { return device.toMap().value(QStringLiteral("address")).toString() == address; });
        setFound(_found);
    }

    /// The scan ends with @a error.
    void fail(const QString& error)
    {
        stopScan();
        emit errorOccurred(error);
    }

    /// How many scans the picker started.
    int scans = 0;

private:
    QVariantList _found;
    bool _scanning = false;
    bool _completed = false;
};

/// The Bluetooth side of a receiver without a radio.
struct ScriptedBluetooth
{
    ScriptedBluetooth() = default;
    ScriptedBluetooth(const ScriptedBluetooth&) = delete;
    ScriptedBluetooth& operator=(const ScriptedBluetooth&) = delete;

    GPSBluetoothPlatform platform()
    {
        return {.supported = supported,
                .createDiscovery = [this](QObject* parent) -> GPSBluetoothDiscovery* {
                    discovery = new ScriptedBluetoothDiscovery(parent);
                    return discovery;
                },
                .createWorker = [this](const QBluetoothDeviceInfo& device, QObject* parent) -> BluetoothWorker* {
                    auto* const created = ScriptedBluetoothWorker::create(device, parent);
                    created->onConnect = [this, created] {
                        if (onConnect) {
                            onConnect(created);
                        }
                    };
                    workers.append(created);
                    records.append(created->record);
                    return created;
                },
                .requestPermission = [this](QObject*, std::function<void(bool)> answer) { answer(permitted); },
                .workerThread = workerThread};
    }

    /// The worker of the latest connection; null before one was asked for and once its session is over.
    ScriptedBluetoothWorker* worker() const { return workers.isEmpty() ? nullptr : workers.last().data(); }

    /// What the latest connection's worker was asked, also after it is gone.
    const BluetoothWorkerRecord& asked() const { return *records.last(); }

    /// Receivers connect over Bluetooth, as in a build with Bluetooth sockets.
    bool supported = true;
    /// The user's answer to the Bluetooth permission.
    bool permitted = true;
    /// Workers get threads of their own, where a test must then script them.
    bool workerThread = false;
    /// Called when a worker is asked to connect, for a connection that answers by itself.
    std::function<void(ScriptedBluetoothWorker*)> onConnect;
    /// The discovery the receiver created; null until the picker asks for it.
    QPointer<ScriptedBluetoothDiscovery> discovery;
    QList<QPointer<ScriptedBluetoothWorker>> workers;
    QList<std::shared_ptr<BluetoothWorkerRecord>> records;
};

}  // namespace GPSTest
