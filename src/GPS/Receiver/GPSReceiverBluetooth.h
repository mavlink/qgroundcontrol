#pragma once

#include "GPSBluetoothLink.h"
#include "GPSReceiverWorker.h"

class GPSBluetoothDiscovery;

/// Both receivers share one on-demand discovery agent and open independent Classic Bluetooth SPP links.
class GPSReceiverBluetooth : public QObject
{
    Q_OBJECT

public:
    explicit GPSReceiverBluetooth(QObject* parent = nullptr, GPSBluetoothPlatform platform = GPSBluetoothPlatform::system());

    bool supported() const { return _platform.supported; }
    /// Created when first asked for; null where Bluetooth is not supported.
    GPSBluetoothDiscovery* discovery();
    /// For a device's address in the form QBluetoothAddress writes it.
    [[nodiscard]] static bool validAddress(const QString& address);
    [[nodiscard]] GPSReceiverWorker::TransportFactory transportFactory(const QString& address, const QString& name);

private:
    const GPSBluetoothPlatform _platform;
    GPSBluetoothDiscovery* _discovery = nullptr;
};
