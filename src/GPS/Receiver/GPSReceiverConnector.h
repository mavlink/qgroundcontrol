#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <QtCore/QString>
#include <QtCore/QStringList>

#include "GPSReceiverConfig.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverWorker.h"
#include "RTKSettings.h"

/// The receiver configuration the application's settings binding supplies as values.
struct GPSReceiverConfiguration
{
    /// Only a configured base is configured by QGroundControl.
    RTKSettings::ReceiverRole receiverRole = RTKSettings::ConfiguredBase;
    /// A passive receiver's RTCM output becomes a correction source for vehicles.
    bool forwardReceiverRtcm = true;
    /// A passive receiver is sent the corrections selected for vehicles, over serial, Bluetooth or TCP.
    bool sendCorrections = false;
    /// A GPSReceiverDescriptor manufacturer, or GPS_AUTOMATIC_MANUFACTURER to detect the family on every connect.
    int baseReceiverManufacturer = GPS_AUTOMATIC_MANUFACTURER;
    RTKSettings::ConnectionType connectionType = RTKSettings::Serial;
    QString tcpHost;
    uint32_t tcpPort = 0;
    uint32_t udpPort = 0;
    /// In upper case, as QBluetoothAddress writes it.
    QString bluetoothAddress;
    QString bluetoothName;
    QString serialDevice;
    uint32_t serialBaudRate = 0;
    GPSBaseStationConfig base;
    /// Keep the saved receiver connected, or discover a configured base on USB when no device is saved.
    bool autoConnect = true;
    bool operator==(const GPSReceiverConfiguration&) const = default;

    /// The connection this configuration uses; builds without serial links connect a serial selection over TCP.
    [[nodiscard]] RTKSettings::ConnectionType effectiveConnectionType() const
    {
        if (connectionType == RTKSettings::Bluetooth) {
            return connectionType;
        }
#ifdef QGC_NO_SERIAL_LINK
        return connectionType == RTKSettings::Udp ? RTKSettings::Udp : RTKSettings::Tcp;
#else
        return connectionType == RTKSettings::Tcp || connectionType == RTKSettings::Udp ? connectionType : RTKSettings::Serial;
#endif
    }

    /// Selects the same receiver, connection, and base mode, which a pending retry and the flash-save
    /// permission were made for.
    [[nodiscard]] bool sameConnection(const GPSReceiverConfiguration& other) const
    {
        return receiverRole == other.receiverRole && baseReceiverManufacturer == other.baseReceiverManufacturer && base.mode.index() == other.base.mode.index() &&
            connectionType == other.connectionType && serialDevice == other.serialDevice && serialBaudRate == other.serialBaudRate && tcpHost == other.tcpHost &&
            tcpPort == other.tcpPort && udpPort == other.udpPort && bluetoothAddress == other.bluetoothAddress;
    }
};

/// One connection attempt. Automatic connections never inherit an operator's permissions.
struct GPSReceiverConnectionOptions
{
    bool allowPersistentChanges = false;
    GPSSurveyAction surveyAction = GPSSurveyAction::Protect;
    /// Set a passive u-blox receiver up to report its position first (GPSReceiverConfig::setUpPosition).
    bool setUpPosition = false;
};

/// Creates a receiver session's worker; tests inject scripted workers.
using GPSReceiverWorkerFactory = std::function<GPSReceiverWorker*(GPSReceiverWorker::TransportFactory, GPSType, const GPSReceiverConfig&, QObject*)>;

/// Holds a serial device for one receiver session until the last copy is released.
using GPSSerialClaim = std::shared_ptr<const void>;

/// The receiver operations GPSReceiverConnectionPolicy drives. They change state without emitting; the receiver emits
/// once its public method or report handler returns.
class GPSReceiverConnector
{
public:
    virtual bool hasReceiver() const = 0;
    virtual void setConnectionError(const QString& message) = 0;
    virtual void endConnection(bool clearError) = 0;
    virtual bool bluetoothReady() const = 0;
    virtual bool connectBluetooth(GPSType type, GPSReceiverConnectionOptions options) = 0;
    virtual bool connectTcp(const QString& host, quint16 port, GPSType type, GPSReceiverConnectionOptions options) = 0;
    virtual bool connectUdp(quint16 port, GPSType type) = 0;
    virtual bool connectSerial(const QString& device, GPSType type, uint32_t baudRate, GPSReceiverConnectionOptions options, GPSSerialClaim claim) = 0;
    /// The device is plugged in and not in its bootloader. @a device is any name of its port, as the saved device is:
    /// one that survives replugging, or a system location.
    virtual bool serialPortAvailable(const QString& device) const = 0;
    /// What a message calls the device: the system location of its port, as the device picker shows it, or the name
    /// itself, or the USB port in it, while no port is listed by it. Empty for a device that then has no name the user knows it by.
    virtual QString serialPortLabel(const QString& device) const = 0;
    /// Whether QGC may open the device. Only a USB device on Android can be one that it may not: the user has not
    /// allowed it.
    virtual bool serialPortAllowed(const QString& device) const = 0;
    /// Eligible RTK ports. Keep a pending retry eligible while its port is temporarily reserved.
    virtual QStringList rtkReceiverPorts(const QString& pending = {}) const = 0;
    /// Claims the device until the last copy is released; empty when it is in use.
    virtual GPSSerialClaim claimSerialPort(const QString& device) = 0;

protected:
    ~GPSReceiverConnector() = default;
};
