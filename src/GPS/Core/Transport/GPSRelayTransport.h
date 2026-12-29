#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include <QtCore/QObject>

#include "GPSDeviceTransport.h"

class GPSRelayDevice;

/// The session's end of a link that an object on another thread serves through a GPSRelayDevice. The link and its
/// receiver must already run at BRIDGE_BAUDRATE.
class GPSRelayTransport : public GPSDeviceTransport
{
public:
    /// Takes @a device, which has no thread or this one, to the calling thread.
    GPSRelayTransport(std::shared_ptr<GPSRelayDevice> device, GPSCancelToken cancelToken, std::chrono::milliseconds openTimeout);
    ~GPSRelayTransport() override;

    /// Creates the transport of one session, on whichever thread that runs. Call this on the thread of @a device, once
    /// the link is connected to it: until the session starts, the device belongs to no thread and Qt keeps what the
    /// link reports.
    [[nodiscard]] static std::function<std::unique_ptr<GPSTransport>(GPSCancelToken)> factory(std::shared_ptr<GPSRelayDevice> device, std::chrono::milliseconds openTimeout);

    GPSOpenResult open() override;
    bool queueCorrection(QByteArrayView bytes, QDeadlineTimer deadline) override;
    bool fatalError() const override;

    unsigned fixedBaudrate() const override { return BRIDGE_BAUDRATE; }

    std::chrono::milliseconds configurationWriteTimeout() const override { return WRITE_TIMEOUT; }

protected:
    QIODevice* device() const override;
    GPSReadResult readFailure() const override;
    GPSWriteResult writeData(QByteArrayView bytes, QDeadlineTimer deadline) override;

private:
    const std::shared_ptr<GPSRelayDevice> _device;
    const std::chrono::milliseconds _openTimeout;
    /// Ends the connection to _device, which the link can keep longer.
    QObject _context;

    static constexpr std::chrono::milliseconds WRITE_TIMEOUT{5000};
};
