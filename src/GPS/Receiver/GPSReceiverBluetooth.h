#pragma once

#include <chrono>

#include "GPSBluetoothLink.h"
#include "GPSReceiverWorker.h"

/// Both receivers share one on-demand discovery agent and open independent Classic Bluetooth SPP links.
class GPSReceiverBluetooth : public QObject
{
    Q_OBJECT

public:
    static constexpr std::chrono::milliseconds OPEN_TIMEOUT{30000};
    static constexpr std::chrono::milliseconds WRITE_TIMEOUT{5000};

    explicit GPSReceiverBluetooth(QObject* parent = nullptr, GPSBluetoothPlatform platform = GPSBluetoothPlatform::system());

    bool supported() const { return _platform.supported; }
    QObject* discovery();
    [[nodiscard]] static bool validAddress(const QString& address);
    [[nodiscard]] GPSReceiverWorker::TransportFactory transportFactory(const QString& address, const QString& name);

private:
    const GPSBluetoothPlatform _platform;
    QObject* _discovery = nullptr;
};
