#include "GPSReceiverBluetooth.h"

#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothAddress>
#include <QtBluetooth/QBluetoothDeviceInfo>

#include "BluetoothDeviceReservation.h"
#include "GPSPipe.h"
#include "GPSPipeTransport.h"

GPSReceiverBluetooth::GPSReceiverBluetooth(QObject* parent, GPSBluetoothPlatform platform)
    : QObject(parent)
    , _platform(std::move(platform))
{}

QObject* GPSReceiverBluetooth::discovery()
{
    if (!supported()) {
        return nullptr;
    }
    if (!_discovery && _platform.createDiscovery) {
        _discovery = _platform.createDiscovery(this);
    }
    return _discovery;
}

bool GPSReceiverBluetooth::validAddress(const QString& address)
{
    const auto trimmed = address.trimmed();
    const QBluetoothAddress device(trimmed);
    return !device.isNull() && trimmed.compare(device.toString(), Qt::CaseInsensitive) == 0;
}

GPSReceiverWorker::TransportFactory GPSReceiverBluetooth::transportFactory(const QString& address, const QString& name)
{
    if (!supported() || !validAddress(address)) {
        return {};
    }
    const QBluetoothAddress device(address.trimmed());
    auto reservation = BluetoothDeviceReservation::acquire(device);
    if (!reservation) {
        return {};
    }
    auto pipe = std::make_shared<GPSPipe>();
    // The link deletes itself once its session is over; as a child it also ends at shutdown.
    (void) new GPSBluetoothLink(pipe, QBluetoothDeviceInfo(device, name, 0), _platform, std::move(reservation), this);
    return GPSPipeTransport::factory(std::move(pipe), {.open = OPEN_TIMEOUT, .write = WRITE_TIMEOUT});
}
