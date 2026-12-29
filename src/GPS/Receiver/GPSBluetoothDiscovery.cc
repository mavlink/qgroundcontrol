#include "GPSBluetoothDiscovery.h"

#include <algorithm>
#include <utility>

#include <QtCore/QVariantMap>

#include "BluetoothConfiguration.h"
#include "GPSReceiverBluetooth.h"

namespace {

class SystemBluetoothDiscovery final : public GPSBluetoothDiscovery
{
public:
    explicit SystemBluetoothDiscovery(QObject* parent)
        : GPSBluetoothDiscovery(parent)
        , _configuration(new BluetoothConfiguration(QStringLiteral("GNSS receiver"), this))
    {
        (void) connect(_configuration, &BluetoothConfiguration::devicesModelChanged, this, [this]() { setFound(_configuration->devicesModel()); });
        (void) connect(_configuration, &BluetoothConfiguration::scanningChanged, this, &GPSBluetoothDiscovery::scanningChanged);
        (void) connect(_configuration, &BluetoothConfiguration::errorOccurred, this, &GPSBluetoothDiscovery::errorOccurred);
        setFound(_configuration->devicesModel());
    }

    bool scanning() const override { return _configuration->scanning(); }

    bool scanCompleted() const override { return _configuration->scanCompleted(); }

    void startScan() override { _configuration->startScan(); }

    void stopScan() override { _configuration->stopScan(); }

private:
    BluetoothConfiguration* const _configuration;
};

}  // namespace

GPSBluetoothDiscovery* GPSBluetoothDiscovery::createSystem(QObject* parent)
{
    return new SystemBluetoothDiscovery(parent);
}

void GPSBluetoothDiscovery::setFound(const QVariantList& found)
{
    QList<GPSBluetoothDevice> devices;
    for (const QVariant& entry : found) {
        const QVariantMap device = entry.toMap();
        const QString address = device.value(QStringLiteral("address")).toString().trimmed().toUpper();
        if (GPSReceiverBluetooth::validAddress(address)) {
            devices.append({.address = address, .name = device.value(QStringLiteral("name")).toString()});
        }
    }
    std::ranges::sort(devices, [](const GPSBluetoothDevice& a, const GPSBluetoothDevice& b) {
        const int order = QString::localeAwareCompare(a.name, b.name);
        return order != 0 ? order < 0 : a.address < b.address;
    });
    if (std::exchange(_devices, devices) != devices) {
        emit devicesChanged();
    }
}
