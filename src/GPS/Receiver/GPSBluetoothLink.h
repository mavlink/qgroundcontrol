#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include "GPSTransport.h"

class BluetoothDeviceReservation;
class BluetoothWorker;
class GPSBluetoothDiscovery;

/// Bluetooth services used by both receivers. Tests can supply a scripted radio.
struct GPSBluetoothPlatform
{
    [[nodiscard]] static GPSBluetoothPlatform system();

    bool supported = false;
    std::function<GPSBluetoothDiscovery*(QObject* parent)> createDiscovery;
    std::function<BluetoothWorker*(const QBluetoothDeviceInfo& device, QObject* parent)> createWorker;
    /// The callback must not run after the context is destroyed.
    std::function<void(QObject* context, std::function<void(bool granted)> answer)> requestPermission;
    /// How long connecting may take, once permission is granted.
    std::chrono::milliseconds openTimeout{30000};
};

/// Runs the Classic Bluetooth worker of one receiver session on the application event loop, for the GPSRelayDevice
/// connected to it. The first error ends the link so that GPSReceiverConnectionPolicy owns all retries, including
/// failures during setup.
class GPSBluetoothLink : public QObject
{
    Q_OBJECT

public:
    GPSBluetoothLink(QBluetoothDeviceInfo device, GPSBluetoothPlatform platform, std::unique_ptr<BluetoothDeviceReservation> reservation, QObject* parent = nullptr);
    /// Reports closed(), as the link can go before its session at shutdown.
    ~GPSBluetoothLink() override;

    void open();
    void write(const QByteArray& bytes);
    /// Disconnects the device and deletes the link later.
    void close();

signals:
    void connecting();
    void opened();
    void received(const QByteArray& bytes);
    void wrote(qint64 bytes);
    void closed(const QString& reason, GPSOpenStatus openFailure);

private:
    void _connect();
    void _end(const QString& reason, GPSOpenStatus openFailure = GPSOpenStatus::Error);

    const QBluetoothDeviceInfo _device;
    const GPSBluetoothPlatform _platform;
    const std::unique_ptr<BluetoothDeviceReservation> _reservation;
    QPointer<BluetoothWorker> _worker;
    bool _ended = false;
};
