#include "BluetoothDeviceReservation.h"

#include <QtCore/QGlobalStatic>
#include <QtCore/QMutex>
#include <QtCore/QSet>

namespace {

struct BluetoothReservations
{
    QMutex mutex;
    QSet<QBluetoothAddress> addresses;
};

Q_GLOBAL_STATIC(BluetoothReservations, bluetoothReservations)

}  // namespace

std::unique_ptr<BluetoothDeviceReservation> BluetoothDeviceReservation::acquire(const QBluetoothAddress& address)
{
    if (address.isNull()) {
        return {};
    }
    auto& reservations = *bluetoothReservations;
    const QMutexLocker lock(&reservations.mutex);
    if (reservations.addresses.contains(address)) {
        return {};
    }
    reservations.addresses.insert(address);
    return std::unique_ptr<BluetoothDeviceReservation>(new BluetoothDeviceReservation(address));
}

bool BluetoothDeviceReservation::inUse(const QBluetoothAddress& address)
{
    auto& reservations = *bluetoothReservations;
    const QMutexLocker lock(&reservations.mutex);
    return reservations.addresses.contains(address);
}

BluetoothDeviceReservation::~BluetoothDeviceReservation()
{
    if (auto* reservations = bluetoothReservations()) {
        const QMutexLocker lock(&reservations->mutex);
        reservations->addresses.remove(_address);
    }
}
