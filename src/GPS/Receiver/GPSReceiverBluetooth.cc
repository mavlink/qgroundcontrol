#include "GPSReceiverBluetooth.h"

#include <memory>
#include <utility>

#include <QtBluetooth/QBluetoothAddress>
#include <QtBluetooth/QBluetoothDeviceInfo>

#include "BluetoothDeviceReservation.h"
#include "GPSBluetoothDiscovery.h"
#include "GPSRelayDevice.h"
#include "GPSRelayTransport.h"

GPSReceiverBluetooth::GPSReceiverBluetooth(QObject* parent, GPSBluetoothPlatform platform)
    : QObject(parent)
    , _platform(std::move(platform))
{}

GPSBluetoothDiscovery* GPSReceiverBluetooth::discovery()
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
    const QBluetoothAddress device(address);
    return !device.isNull() && address == device.toString();
}

GPSReceiverWorker::TransportFactory GPSReceiverBluetooth::transportFactory(const QString& address, const QString& name)
{
    if (!supported() || !validAddress(address)) {
        return {};
    }
    const QBluetoothAddress device(address);
    auto reservation = BluetoothDeviceReservation::acquire(device);
    if (!reservation) {
        return {};
    }
    auto relay = std::make_shared<GPSRelayDevice>();
    // The link deletes itself once its session is over; as a child it also ends at shutdown.
    auto* const link = new GPSBluetoothLink(QBluetoothDeviceInfo(device, name, 0), _platform, std::move(reservation), relay->input(), this);
    (void) connect(relay.get(), &GPSRelayDevice::openRequested, link, &GPSBluetoothLink::open);
    (void) connect(relay.get(), &GPSRelayDevice::writeRequested, link, &GPSBluetoothLink::write);
    (void) connect(relay.get(), &GPSRelayDevice::closeRequested, link, &GPSBluetoothLink::close);
    (void) connect(link, &GPSBluetoothLink::connecting, relay.get(), &GPSRelayDevice::linkConnecting);
    (void) connect(link, &GPSBluetoothLink::opened, relay.get(), &GPSRelayDevice::linkOpened);
    (void) connect(link, &GPSBluetoothLink::received, relay.get(), &GPSRelayDevice::linkReceived);
    (void) connect(link, &GPSBluetoothLink::wrote, relay.get(), &GPSRelayDevice::linkWrote);
    (void) connect(link, &GPSBluetoothLink::writeExpired, relay.get(), &GPSRelayDevice::linkWriteExpired);
    (void) connect(link, &GPSBluetoothLink::closed, relay.get(), &GPSRelayDevice::linkClosed);
    return GPSRelayTransport::factory(std::move(relay), _platform.openTimeout);
}

void GPSReceiverBluetooth::afterRelease(const QString& address, QObject* context, std::function<void()> callback)
{
    const auto links = findChildren<GPSBluetoothLink*>(Qt::FindDirectChildrenOnly);
    for (const GPSBluetoothLink* const link : links) {
        if (link->device().address() == QBluetoothAddress(address)) {
            (void) connect(link, &QObject::destroyed, context, std::move(callback), Qt::QueuedConnection);
            return;
        }
    }
    callback();
}
