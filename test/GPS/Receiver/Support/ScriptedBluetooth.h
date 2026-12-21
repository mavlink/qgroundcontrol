#pragma once

#include <functional>
#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

#include "Bluetooth/Support/ScriptedBluetoothWorker.h"
#include "GPSBluetoothLink.h"
#include "GPSReceiverBluetooth.h"

/// A Bluetooth platform without a radio, for the suites of the receiver and its settings: scripted workers, a
/// permission the test gives, and a device discovery the test fills.
namespace GPSTest {

using BluetoothTest::BluetoothWorkerRecord;
using BluetoothTest::ScriptedBluetoothWorker;

/// The device discovery the receiver's Bluetooth device picker scans with, as the test fills it: the properties,
/// methods and signal of BluetoothConfiguration that the picker uses.
class ScriptedBluetoothDiscovery : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList devicesModel READ devicesModel NOTIFY devicesModelChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(bool scanCompleted READ scanCompleted NOTIFY scanningChanged)

public:
    using QObject::QObject;

    QVariantList devicesModel() const { return _devices; }

    bool scanning() const { return _scanning; }
    bool scanCompleted() const { return _completed; }

    Q_INVOKABLE void startScan()
    {
        ++scans;
        _completed = false;
        _devices.clear();
        emit devicesModelChanged();
        _scanning = true;
        emit scanningChanged();
    }

    Q_INVOKABLE void stopScan()
    {
        if (std::exchange(_scanning, false)) {
            emit scanningChanged();
        }
    }

    /// The scan finds the device @a name at @a address.
    void find(const QString& name, const QString& address)
    {
        _devices.append(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("address"), address}});
        emit devicesModelChanged();
    }

    void finish()
    {
        _completed = true;
        stopScan();
    }

    void remove(const QString& address)
    {
        _devices.removeIf([&](const QVariant& device) { return device.toMap().value(QStringLiteral("address")).toString() == address; });
        emit devicesModelChanged();
    }

    /// The scan ends with @a error.
    void fail(const QString& error)
    {
        stopScan();
        emit errorOccurred(error);
    }

    /// How many scans the picker started.
    int scans = 0;

signals:
    void devicesModelChanged();
    void scanningChanged();
    void errorOccurred(const QString& errorString);

private:
    QVariantList _devices;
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
                .createDiscovery = [this](QObject* parent) -> QObject* {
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
                .requestPermission = [this](QObject*, std::function<void(bool)> answer) { answer(permitted); }};
    }

    /// The worker of the latest connection; null before one was asked for and once its session is over.
    ScriptedBluetoothWorker* worker() const { return workers.isEmpty() ? nullptr : workers.last().data(); }

    /// What the latest connection's worker was asked, also after it is gone.
    const BluetoothWorkerRecord& asked() const { return *records.last(); }

    /// Receivers connect over Bluetooth, as in a build with Bluetooth sockets.
    bool supported = true;
    /// The user's answer to the Bluetooth permission.
    bool permitted = true;
    /// Called when a worker is asked to connect, for a connection that answers by itself.
    std::function<void(ScriptedBluetoothWorker*)> onConnect;
    /// The discovery the receiver created; null until the picker asks for it.
    QPointer<ScriptedBluetoothDiscovery> discovery;
    QList<QPointer<ScriptedBluetoothWorker>> workers;
    QList<std::shared_ptr<BluetoothWorkerRecord>> records;
};

}  // namespace GPSTest
