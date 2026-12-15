#pragma once

#include <functional>
#include <memory>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include "GPSPipeLink.h"

class BluetoothDeviceReservation;
class BluetoothWorker;
class GPSPipe;

/// Bluetooth services used by both receivers. Tests can supply a scripted radio.
struct GPSBluetoothPlatform
{
    [[nodiscard]] static GPSBluetoothPlatform system();

    bool supported = false;
    std::function<QObject*(QObject* parent)> createDiscovery;
    std::function<BluetoothWorker*(const QBluetoothDeviceInfo& device, QObject* parent)> createWorker;
    /// The callback must not run after the context is destroyed.
    std::function<void(QObject* context, std::function<void(bool granted)> answer)> requestPermission;
};

/// Runs the Classic Bluetooth worker on the application event loop. The first error ends the session
/// so that GPSReceiverConnectionPolicy owns all retries, including failures during setup.
class GPSBluetoothLink : public GPSPipeLink
{
    Q_OBJECT

public:
    GPSBluetoothLink(std::shared_ptr<GPSPipe> pipe, QBluetoothDeviceInfo device, GPSBluetoothPlatform platform, std::unique_ptr<BluetoothDeviceReservation> reservation,
                     QObject* parent = nullptr);
    ~GPSBluetoothLink() override;

protected:
    void openLink() override;
    void writeLink(const QByteArray& bytes) override;
    void closeLink() override;

private:
    void _connect();
    void _end(const QString& detail);

    const QBluetoothDeviceInfo _device;
    const GPSBluetoothPlatform _platform;
    const std::unique_ptr<BluetoothDeviceReservation> _reservation;
    QPointer<BluetoothWorker> _worker;
    bool _ended = false;
};
