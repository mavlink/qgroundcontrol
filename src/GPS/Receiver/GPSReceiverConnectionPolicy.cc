#include "GPSReceiverConnectionPolicy.h"

#include <utility>

#include <QtCore/QStringList>

#include "GPSReceiverConfig.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialPortManager.h"
#endif

QGC_LOGGING_CATEGORY(GPSReceiverConnectionPolicyLog, "GPS.Receiver.GPSReceiverConnectionPolicy")

GPSReceiverConnectionPolicy::GPSReceiverConnectionPolicy(GPSReceiverConnector& receiver, const GPSReceiverConfiguration& configuration, RuntimeScheduler* scheduler)
    : _receiver(receiver)
    , _configuration(configuration)
    , _scheduler(scheduler)
{}

void GPSReceiverConnectionPolicy::configurationChanged(const GPSReceiverConfiguration& previous)
{
    const bool connectionChanged = !previous.sameConnection(_configuration);
    const bool turnedOn = !previous.autoConnect && _configuration.autoConnect;
    const bool turnedOff = previous.autoConnect && !_configuration.autoConnect;
    if (connectionChanged || turnedOff) {
        _cancelRetries();
    }
    if (turnedOn) {
        _startPending = true;
        if (_state == State::Connected && !connectionChanged) {
            // A saved receiver the user already connected is kept connected from now on.
            _state = State::KeepingConnected;
        } else if (_state == State::Paused) {
            _state = State::Idle;
        }
    }
}

void GPSReceiverConnectionPolicy::_cancelRetries()
{
    if (_keepsSaved()) {
        qCDebug(GPSReceiverConnectionPolicyLog) << "Automatic reconnect cancelled";
    }
    if (!_receiver.hasReceiver()) {
        // Nothing reconnects any more, so a message about the pending reconnect would be stale.
        if (_keepsSaved() || _retryDeadlineUs) {
            _receiver.setConnectionError({});
        }
        if (_state != State::Paused) {
            _state = State::Idle;
        }
    } else if (_keepsSaved()) {
        _state = State::Connected;
    }
    _autoPort.clear();
#ifndef QGC_NO_SERIAL_LINK
    _waitingPorts.clear();
#endif
    _retryDeadlineUs.reset();
    _retryBackoff.reset();
}

void GPSReceiverConnectionPolicy::_release()
{
    _cancelRetries();
    if (_state != State::Paused) {
        _state = State::Idle;
    }
}

void GPSReceiverConnectionPolicy::reset()
{
    _release();
    _startPending = false;
}

bool GPSReceiverConnectionPolicy::connectConfigured(GPSReceiverConnectionOptions options)
{
    // A rejected request leaves the current connection's ownership and retries as they are.
    if (_receiver.hasReceiver()) {
        _receiver.setConnectionError(tr("Disconnect the current receiver before connecting another."));
        return false;
    }
    reset();
    _state = State::Idle;
    if (!_connectConfigured(options)) {
        return false;
    }
    _state = State::Connected;
    return true;
}

void GPSReceiverConnectionPolicy::pause()
{
    reset();
    _state = State::Paused;
}

void GPSReceiverConnectionPolicy::disconnectConfigured()
{
    pause();
    _receiver.endConnection(true);
}

void GPSReceiverConnectionPolicy::receiverReady()
{
    if (_state == State::Connected && _configuration.autoConnect) {
        _state = State::KeepingConnected;
        qCDebug(GPSReceiverConnectionPolicyLog) << "Automatic reconnect armed for the saved receiver";
    }
    _retryDeadlineUs.reset();
    _retryBackoff.reset();
}

GPSReceiverSessionOutcome GPSReceiverConnectionPolicy::sessionEnded(GPSConnectionError error, bool portRemoved)
{
    if (error == GPSConnectionError::PermissionDenied) {
        pause();
        return GPSReceiverSessionOutcome::None;
    }
    if (_state == State::Discovered && _discoveryEnabled()) {
        if (portRemoved) {
            // Discovery connects the receiver again when it returns.
            _release();
            return GPSReceiverSessionOutcome::Unplugged;
        }
        _scheduleRetry();
        return GPSReceiverSessionOutcome::AutoRetrying;
    }
    if (_state == State::KeepingConnected) {
        if (portRemoved) {
            _state = State::WaitingForPort;
            return GPSReceiverSessionOutcome::WaitingForPort;
        }
        _scheduleRetry();
        return GPSReceiverSessionOutcome::Retrying;
    }
    _release();
    return GPSReceiverSessionOutcome::None;
}

void GPSReceiverConnectionPolicy::_scheduleRetry()
{
    const auto delay = _retryBackoff.next();
    qCDebug(GPSReceiverConnectionPolicyLog) << "Retrying the receiver connection in" << delay.count() << "ms";
    _retryDeadlineUs = _scheduler->nowUs() + static_cast<quint64>(std::chrono::microseconds(delay).count());
}

int GPSReceiverConnectionPolicy::retrySeconds() const
{
    if (!_retryDeadlineUs || _receiver.hasReceiver()) {
        return -1;
    }
    const auto now = _scheduler->nowUs();
    const auto remaining = std::chrono::microseconds(*_retryDeadlineUs > now ? *_retryDeadlineUs - now : 0);
    return static_cast<int>(std::chrono::ceil<std::chrono::seconds>(remaining).count());
}

void GPSReceiverConnectionPolicy::retryNow()
{
    if (retrySeconds() >= 0) {
        // Only shorten this delay. The next attempt still belongs to the policy and uses its normal checks.
        _retryDeadlineUs = _scheduler->nowUs();
        update();
    }
}

void GPSReceiverConnectionPolicy::update()
{
    if (!_configuration.autoConnect || _state == State::Paused || _receiver.hasReceiver()) {
        return;
    }
    if (std::exchange(_startPending, false) && _hasSavedReceiver()) {
        _state = State::KeepingConnected;
    }
    if (_keepsSaved()) {
        _updateSaved();
    } else if (_discoveryEnabled()) {
        _updateDiscovery();
    }
}

bool GPSReceiverConnectionPolicy::_hasSavedReceiver() const
{
    switch (_configuration.effectiveConnectionType()) {
    case RTKSettings::Serial:
        return !_configuration.serialDevice.trimmed().isEmpty();
    case RTKSettings::Bluetooth:
        return _receiver.bluetoothReady();
    case RTKSettings::Tcp:
        return !_configuration.tcpHost.trimmed().isEmpty() && _configuration.tcpPort != 0;
    case RTKSettings::Udp:
        // UDP only receives, so it cannot carry a configured base.
        return _configuration.receiverRole != RTKSettings::ConfiguredBase;
    }
    return false;
}

bool GPSReceiverConnectionPolicy::_discoveryEnabled() const
{
#ifdef QGC_NO_SERIAL_LINK
    return false;
#else
    // Discovery configures known base receivers, so it never replaces a saved, network or passive receiver.
    return _configuration.autoConnect && _state != State::Paused && _configuration.receiverRole == RTKSettings::ConfiguredBase &&
        _configuration.effectiveConnectionType() == RTKSettings::Serial && _configuration.serialDevice.trimmed().isEmpty();
#endif
}

void GPSReceiverConnectionPolicy::_updateSaved()
{
#ifndef QGC_NO_SERIAL_LINK
    if (_configuration.effectiveConnectionType() == RTKSettings::Serial) {
        const QString device = _configuration.serialDevice.trimmed();
        const bool available = _receiver.serialPortAvailable(device);
        if (!_keepsSaved()) {
            // That scanned the ports, and the receiver paused on what it found.
            return;
        }
        if (!available) {
            if (std::exchange(_state, State::WaitingForPort) != State::WaitingForPort) {
                _retryDeadlineUs.reset();
                const QString label = _receiver.serialPortLabel(device);
                if (label.isEmpty()) {
                    _receiver.setConnectionError(tr("Waiting for the receiver on USB."));
                } else {
                    //: %1 is a serial device, such as /dev/ttyACM0, COM3 or USB port 9.3
                    _receiver.setConnectionError(tr("Waiting for the receiver on %1.").arg(label));
                }
            }
            return;
        }
        if (std::exchange(_state, State::KeepingConnected) == State::WaitingForPort) {
            // Retry as soon as the receiver returns instead of waiting out the backoff.
            _attemptSaved();
            return;
        }
    }
#endif
    if (!_retryDeadlineUs || _scheduler->nowUs() >= *_retryDeadlineUs) {
        _attemptSaved();
    }
}

void GPSReceiverConnectionPolicy::_attemptSaved()
{
    _retryDeadlineUs.reset();
    // Automatic attempts never inherit permission to save to flash or replace a survey.
    if (!_connectConfigured({}) && _state == State::KeepingConnected) {
        _scheduleRetry();
    }
}

bool GPSReceiverConnectionPolicy::_connectConfigured(GPSReceiverConnectionOptions options)
{
    const bool configuredBase = _configuration.receiverRole == RTKSettings::ConfiguredBase;
    const auto type = configuredBase ? gpsReceiverTypeForManufacturer(_configuration.baseReceiverManufacturer) : std::optional(GPSType::passive);
    if (!type) {
        _receiver.setConnectionError(tr("Select a receiver type before connecting."));
        return false;
    }
    const auto connection = _configuration.effectiveConnectionType();
    if (connection == RTKSettings::Bluetooth) {
        return _receiver.connectBluetooth(*type, options);
    }
    if (connection == RTKSettings::Tcp) {
        const QString host = _configuration.tcpHost.trimmed();
        const uint tcpPort = _configuration.tcpPort;
        if (host.isEmpty() || tcpPort == 0 || tcpPort > 65535) {
            _receiver.setConnectionError(tr("Enter the receiver's TCP host and port."));
            return false;
        }
        return _receiver.connectTcp(host, static_cast<quint16>(tcpPort), *type, options);
    }
    if (connection == RTKSettings::Udp) {
        const uint udpPort = _configuration.udpPort;
        if (configuredBase) {
            _receiver.setConnectionError(tr("A configured base needs a serial, TCP or Bluetooth connection. UDP only receives data."));
            return false;
        }
        if (udpPort == 0 || udpPort > 65535) {
            _receiver.setConnectionError(tr("Enter the UDP port that receives the data."));
            return false;
        }
        return _receiver.connectUdp(static_cast<quint16>(udpPort), *type);
    }
#ifndef QGC_NO_SERIAL_LINK
    const QString device = _configuration.serialDevice.trimmed();
    if (!_receiver.serialPortAvailable(device)) {
        _receiver.setConnectionError(tr("Select an available serial device that is not a bootloader."));
        return false;
    }
    const auto baud = _configuration.serialBaudRate;
    if (baud != 0 && !gpsValidExplicitBaudRate(baud)) {
        _receiver.setConnectionError(gpsReceiverConfigErrorText(GPSReceiverConfigError::InvalidBaudRate));
        return false;
    }
    auto claim = _receiver.claimSerialPort(device);
    if (!claim) {
        _receiver.setConnectionError(tr("The selected serial device is already in use."));
        return false;
    }
    return _receiver.connectSerial(device, *type, baud, options, std::move(claim));
#else
    return false;
#endif
}

void GPSReceiverConnectionPolicy::_updateDiscovery()
{
#ifndef QGC_NO_SERIAL_LINK
    const QStringList receivers = _receiver.rtkReceiverPorts(_autoPort);
    // On Android the user allows each USB device by itself, and may never allow the first receiver listed. One
    // that QGC may not open is passed over while it may open another.
    QStringList allowed;
    for (const QString& device : receivers) {
        if (_receiver.serialPortAllowed(device)) {
            allowed.append(device);
        }
    }
    if (_state == State::Discovered) {
        const bool passedOver = !allowed.isEmpty() && !_receiver.serialPortAllowed(_autoPort);
        // A different device can reuse the tty between a failed attempt and its retry.
        if (receivers.contains(_autoPort) && !passedOver) {
            if (!_retryDeadlineUs || _scheduler->nowUs() >= *_retryDeadlineUs) {
                _connectDiscovered(_autoPort);
            }
            return;
        }
        // The receiver being retried was unplugged, and discovery finds it again when it returns, or is passed over.
        _release();
    }
    _waitingPorts.removeIf([&receivers](const QString& device) { return !receivers.contains(device); });
    const QStringList& candidates = allowed.isEmpty() ? receivers : allowed;
    const quint64 nowUs = _scheduler->nowUs();
    for (const QString& device : candidates) {
        if (_waitingPorts.settled(device, nowUs)) {
            _connectDiscovered(device);
            return;
        }
    }
#endif
}

#ifndef QGC_NO_SERIAL_LINK
void GPSReceiverConnectionPolicy::_connectDiscovered(const QString& device)
{
    auto claim = _receiver.claimSerialPort(device);
    if (!claim) {
        return;
    }
    _state = State::Discovered;
    _autoPort = device;
    _waitingPorts.clear();
    _retryDeadlineUs.reset();
    // The USB identity only chose the port; the saved manufacturer chooses the family, detecting it when Automatic.
    const auto type = gpsReceiverTypeForManufacturer(_configuration.baseReceiverManufacturer);
    if (!type) {
        _receiver.setConnectionError(tr("Select a receiver type before connecting."));
    }
    if (!type || !_receiver.connectSerial(device, *type, 0, {}, std::move(claim))) {
        _scheduleRetry();
    }
}
#endif
