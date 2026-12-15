#pragma once

#include <memory>

#include <QtBluetooth/QBluetoothAddress>

/// Exclusive use of a Bluetooth address across vehicle links and GNSS receivers.
class BluetoothDeviceReservation
{
public:
    ~BluetoothDeviceReservation();
    Q_DISABLE_COPY_MOVE(BluetoothDeviceReservation)

    [[nodiscard]] static std::unique_ptr<BluetoothDeviceReservation> acquire(const QBluetoothAddress& address);
    [[nodiscard]] static bool inUse(const QBluetoothAddress& address);

private:
    explicit BluetoothDeviceReservation(const QBluetoothAddress& address)
        : _address(address)
    {}

    const QBluetoothAddress _address;
};
