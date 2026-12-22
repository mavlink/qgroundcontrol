#include "GPSReceiver.h"

#include "GPSCorrectionManager.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverConnectionPolicy.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverFactGroup.h"
#include "GPSReceiverMessages.h"
#include "GPSReceiverSession.h"
#include "GPSSourceHealth.h"
#include "PositionManager.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"
#include "SettingsManager.h"
#include "TCPGPSTransport.h"
#include "UDPGPSTransport.h"
#include "UnitsSettings.h"

#ifndef QGC_NO_SERIAL_LINK
#include "SerialGPSTransport.h"
#include "SerialPortManager.h"
#endif

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>
#include <variant>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QSet>
#include <QtCore/QSettings>
#include <QtNetwork/QHostAddress>

QGC_LOGGING_CATEGORY(GPSReceiverLog, "GPS.Receiver.GPSReceiver")

namespace {

QString tcpReceiverSource(const QString& host, uint32_t port)
{
    QString name = host.trimmed();
    const QHostAddress address(name);
    if (address.isNull()) {
        name = name.toCaseFolded();
    } else {
        // A dual-stack bridge can also be reached by the IPv4-mapped form of its address.
        bool ipv4 = false;
        const quint32 value = address.toIPv4Address(&ipv4);
        name = (ipv4 ? QHostAddress(value) : address).toString();
    }
    return QStringLiteral("tcp:%1:%2").arg(name, QString::number(port));
}

struct DetectionHistory
{
    static constexpr unsigned MAX_MISSES = 3;
    GPSReceiverHint hint;
    unsigned misses = 0;
};

DetectionHistory previousDetection(const QString& key, GPSType type)
{
    const auto values = QSettings().value(key).toStringList();
    if (values.size() != 2 && values.size() != 3) {
        return {};
    }
    const auto family = gpsReceiverTypeForManufacturer(values[0].toInt());
    const unsigned baud = values[1].toUInt();
    if (!family || *family == GPSType::automatic || !gpsValidExplicitBaudRate(baud)) {
        return {};
    }
    if (type == GPSType::automatic ? *family == GPSType::passive : *family != type) {
        return {};
    }
    bool valid = false;
    const unsigned misses = values.value(2).toUInt(&valid);
    if (values.size() == 3 && (!valid || misses >= DetectionHistory::MAX_MISSES)) {
        return {};
    }
    return {{*family, baud}, misses};
}

void saveDetection(const QString& key, GPSReceiverHint hint, unsigned misses = 0)
{
    if (key.isEmpty() || hint.family == GPSType::automatic || !gpsValidExplicitBaudRate(hint.baud)) {
        return;
    }
    if (misses >= DetectionHistory::MAX_MISSES) {
        QSettings().remove(key);
        return;
    }
    QStringList values{QString::number(gpsReceiverManufacturerForType(hint.family)), QString::number(hint.baud)};
    if (misses) {
        values.append(QString::number(misses));
    }
    QSettings().setValue(key, values);
}

GPSReceiverMessages::SurveyState surveyState(GPSReceiverFactGroup& facts)
{
    using GPSReceiverMessages::SurveyState;
    if (!facts.telemetryAvailable() || !facts.active()->rawValue().toBool()) {
        return SurveyState::Inactive;
    }
    const std::chrono::seconds minimum{facts.targetDuration()->rawValue().toLongLong()};
    if (minimum <= std::chrono::seconds::zero()) {
        return SurveyState::Active;
    }
    // Only receiver-reported survey time advances the warning, even when reports pause.
    const std::chrono::seconds duration{facts.currentDuration()->rawValue().toLongLong()};
    const double limit = facts.targetAccuracy()->rawValue().toDouble();
    if (duration < minimum) {
        return limit > 0 ? SurveyState::Observing : SurveyState::Active;
    }
    if (!std::isfinite(limit)) {
        return SurveyState::Confirming;
    }
    const double accuracy = facts.currentAccuracy()->rawValue().toDouble();
    if (!std::isfinite(accuracy) || accuracy < 0) {
        return SurveyState::AwaitingAccuracy;
    }
    // NAV-SVIN converts 0.1 mm units to meters. The same limit can round differently in the settings.
    if (accuracy <= limit || qFuzzyCompare(accuracy, limit)) {
        return SurveyState::Confirming;
    }
    static constexpr std::chrono::minutes gracePeriod{3};
    return duration >= minimum + gracePeriod ? SurveyState::Overdue : SurveyState::AboveLimit;
}

void logConnectionError(GPSConnectionError error, const QString& detail)
{
    switch (error) {
    case GPSConnectionError::OpenFailed:
        qCWarning(GPSReceiverLog) << "Failed to open GPS receiver transport:" << detail;
        break;
    case GPSConnectionError::DetectionFailed:
        qCWarning(GPSReceiverLog) << "GPS receiver detection failed:" << detail;
        break;
    case GPSConnectionError::ConfigFailed:
    case GPSConnectionError::ConsentRequired:
        qCWarning(GPSReceiverLog) << "GPS receiver did not accept configuration";
        break;
    case GPSConnectionError::ProtocolError:
        qCWarning(GPSReceiverLog) << "GPS receiver protocol error, connection lost:" << detail;
        break;
    case GPSConnectionError::DeviceError:
        qCWarning(GPSReceiverLog) << "GPS device error, connection lost:" << detail;
        break;
    case GPSConnectionError::None:
        break;
    }
}

}  // namespace

GPSReceiver::GPSReceiver(QObject* parent, RuntimeScheduler* scheduler, const Dependencies& dependencies)
    : QObject(parent)
    , _correctionManager(dependencies.corrections)
    , _positionManager(dependencies.positions)
    , _positionOnly(dependencies.positionOnly)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _positionHealth(new GPSSourceHealth(this, _scheduler))
    , _outputOverflowTask(_scheduler, this)
    , _pollTask(_scheduler, this)
#ifndef QGC_NO_SERIAL_LINK
    , _serialPorts(dependencies.serialPorts)
#endif
{
    qCDebug(GPSReceiverLog) << this;
    // A silent receiver stays connected, so its last solution must not remain on display.
    connect(_positionHealth, &GPSSourceHealth::positionChanged, this, [this]() {
        if (_positionHealth->state() == GPSSourceHealth::State::Stale) {
            _clearStaleSolution();
        }
    });
    _connection = std::make_unique<GPSReceiverConnectionPolicy>(static_cast<GPSReceiverConnector&>(*this), _configuration, _scheduler);
    _facts = new GPSReceiverFactGroup(this);
    auto* const units = SettingsManager::instance()->unitsSettings();
    connect(units->horizontalDistanceUnits(), &Fact::rawValueChanged, this, &GPSReceiver::_emitChanges);
    connect(units->verticalDistanceUnits(), &Fact::rawValueChanged, this, &GPSReceiver::_emitChanges);
    _notified.receiver = _receiverState();
#ifndef QGC_NO_SERIAL_LINK
    _serialTransportFactory = [](const QString& device, GPSCancelToken cancelToken) { return std::make_unique<SerialGPSTransport>(device, std::move(cancelToken)); };
    if (_serialPorts) {
        connect(_serialPorts, &SerialPortManager::portsEnumerated, this, &GPSReceiver::_onSerialPortsEnumerated);
    }
#endif
}

void GPSReceiver::setConfiguration(const Configuration& configuration)
{
    if (_configuration == configuration) {
        return;
    }
    if (surveyDecisionRequired()) {
        _surveyEndpoint.clear();
        _setError();
    }
    Configuration previous = std::exchange(_configuration, configuration);
#ifndef QGC_NO_SERIAL_LINK
    const bool deviceChanged = previous.serialDevice != _configuration.serialDevice;
    // Another name of the port that the device was saved by is the same connection: the saved device takes the
    // persistent name of its port while the receiver is connected on it.
    if (_serialPorts && _serialPorts->isSamePort(previous.serialDevice, _configuration.serialDevice)) {
        previous.serialDevice = _configuration.serialDevice;
    }
#endif
    if (!previous.sameConnection(_configuration)) {
        _setPersistentChangesAllowed(false);
        if (!_session) {
            _history = {};
        }
    }
    if (!_session && previous.autoConnect && !_configuration.autoConnect) {
        _history.pause(_scheduler->nowMs());
    }
    _connection->configurationChanged(previous);
    ++_configurationRevision;
    _emitChanges();
#ifndef QGC_NO_SERIAL_LINK
    // The entry of the port that the saved device names goes by that name.
    if (deviceChanged && _serialPorts && !_serialPortEntries.isEmpty()) {
        _updateSerialPortEntries();
    }
#endif
}

void GPSReceiver::setPersistentChangesAllowed(bool allowed)
{
    _setPersistentChangesAllowed(allowed);
    _emitChanges();
}

void GPSReceiver::_setPersistentChangesAllowed(bool allowed)
{
    if (!_destroying) {
        _persistentChangesAllowed = allowed;
    }
}

bool GPSReceiver::connectionSupported() const
{
    return _configuration.receiverRole != RTKSettings::ConfiguredBase || effectiveConnectionType() != RTKSettings::Udp;
}

bool GPSReceiver::baseModeSupported() const
{
    const GPSReceiverPresentation presentation = capabilitiesFor(_configuration.receiverRole, _configuration.baseReceiverManufacturer);
    if (presentation.passive) {
        return true;
    }
    return std::visit(
        [&presentation]<typename Mode>(const Mode&) {
            if constexpr (std::is_same_v<Mode, GPSBaseStationConfig::Fixed>) {
                return presentation.rtkBase;
            } else if constexpr (std::is_same_v<Mode, GPSBaseStationConfig::SurveyIn>) {
                return presentation.surveyIn;
            } else {
                return presentation.receiverAveraging;
            }
        },
        _configuration.base.mode);
}

bool GPSReceiver::canConnect() const
{
    const GPSReceiverPresentation presentation = capabilitiesFor(_configuration.receiverRole, _configuration.baseReceiverManufacturer);
    return (presentation.specificReceiver || presentation.automatic) && baseModeSupported() && connectionSupported();
}

void GPSReceiver::setWorkerFactory(WorkerFactory factory)
{
    if (_destroying) {
        return;
    }
    if (hasReceiver()) {
        qCWarning(GPSReceiverLog) << "Inject the worker factory before connecting a receiver";
        return;
    }
    _workerFactory = std::move(factory);
}

GPSReceiver::~GPSReceiver()
{
    _destroying = true;
    // The policy must not run against a partially destroyed receiver.
    _connection.reset();
    _retireSession();

    qCDebug(GPSReceiverLog) << this;
}

GPSReceiver::ReceiverState GPSReceiver::_receiverState() const
{
    return {.hasReceiver = hasReceiver(),
            .canDisconnect = canDisconnect(),
            .baseMode = activeBaseMode(),
            .endpoint = activeEndpoint(),
            .identity = receiverIdentity(),
            .detected = detectedReceiver(),
            .reconnecting = reconnecting(),
            .surveyDecisionRequired = surveyDecisionRequired(),
            .surveyIdentityUnverified = surveyIdentityUnverified(),
            .presentation = activePresentation(),
            .role = activeRole(),
            .forwardingCorrections = forwardingCorrections(),
            .fixedBaseMismatch = fixedBaseMismatch(),
            .correctionOutputWarning = correctionOutputWarning()};
}

void GPSReceiver::_emitChanges()
{
    if (_destroying) {
        return;
    }
    // Starting or stopping to reconnect the saved receiver is a session change.
    if (reconnecting() != _notified.receiver.reconnecting) {
        _setPersistentChangesAllowed(false);
    }
    if (std::exchange(_notified.configurationRevision, _configurationRevision) != _configurationRevision) {
        emit configurationChanged();
    }
    if (std::exchange(_notified.persistentChangesAllowed, _persistentChangesAllowed) != _persistentChangesAllowed) {
        emit persistentChangesAllowedChanged();
    }
    const QString error = errorMessage();
    if (std::exchange(_notified.errorMessage, error) != error) {
        emit errorMessageChanged();
    }
    const ReceiverState receiver = _receiverState();
    if (std::exchange(_notified.receiver, receiver) != receiver) {
        emit receiverChanged();
    }
    auto diagnostics = _history.snapshot(_scheduler->nowMs());
    diagnostics.retrySeconds = _connection->retrySeconds();
    if (_session) {
        _session->updateTimings(diagnostics);
    }
    if (_notified.diagnostics != diagnostics) {
        _notified.diagnostics = std::move(diagnostics);
        emit diagnosticsChanged();
    }
    const QString status = statusText();
    if (std::exchange(_notified.statusText, status) != status) {
        emit statusTextChanged();
    }
    const QString label = summaryLabel();
    if (std::exchange(_notified.summaryLabel, label) != label) {
        emit summaryLabelChanged();
    }
}

void GPSReceiver::_resetStatus()
{
    _outputOverflowUs = 0;
    _clearOutputOverflowWarning();
    _facts->_reset();
}

void GPSReceiver::_clearOutputOverflowWarning()
{
    _outputOverflowTask.cancel();
    _outputOverflowWarning.clear();
}

void GPSReceiver::_clearStaleSolution()
{
    _facts->_clearSolution();
    _emitChanges();
}

QString GPSReceiver::errorMessage() const
{
    return _errorMessage.isEmpty() ? _outputOverflowWarning : _errorMessage;
}

void GPSReceiver::_updateOutputOverflow(uint64_t receiptUs)
{
    if (receiptUs == 0 || std::exchange(_outputOverflowUs, receiptUs) == receiptUs) {
        return;
    }
    const bool correctionsEnabled = activeRole() == RTKSettings::ConfiguredBase && !_correctionsWithheld();
    _outputOverflowWarning = GPSReceiverMessages::outputOverflow(correctionsEnabled, _session && _session->compactObservations());
    _outputOverflowTask.schedule(OUTPUT_OVERFLOW_WARNING_DURATION, [this]() {
        _outputOverflowWarning.clear();
        _emitChanges();
    });
}

void GPSReceiver::_onGPSConnect()
{
    _setError();
    _connection->receiverReady();
    _setPersistentChangesAllowed(false);
    GPSReceiverSession* const session = _session;
    if (!session) {
        return;
    }
    _history.ready(_scheduler->nowMs());
    _facts->_setConfigured(session->surveyTargets());
    if (session == _session) {
        session->registerPosition(_positionManager, _positionHealth, _positionOnly ? PositionManager::Receiver::Position : PositionManager::Receiver::Rtk);
    }
    _emitChanges();
#ifndef QGC_NO_SERIAL_LINK
    _usePersistentSerialDevice();
#endif
}

void GPSReceiver::_onReceiverDetected()
{
    _history.detected(_session->detectedType().value_or(_session->family()));
    _setPersistentChangesAllowed(false);
    if (activeRole() == RTKSettings::Passive) {
        // Keep the last overflow receipt so returning to UBX cannot replay the same warning.
        _clearOutputOverflowWarning();
        _facts->_clearSolution();
    }
    _emitChanges();
}

void GPSReceiver::_onInputProblem(GPSInputProblem problem)
{
    _setError(GPSReceiverMessages::inputProblem(problem, _session ? _session->detectedType() : std::nullopt, activeEndpoint(), forwardingCorrections(), _positionOnly));
    _emitChanges();
}

void GPSReceiver::_endSession(GPSConnectionError error, const QString& detail, bool portRemoved)
{
    // The family an Automatic session detected, else the selected one.
    const auto* family = _session ? gpsReceiverDescriptorForManufacturer(_session->manufacturer()) : nullptr;
    _setPersistentChangesAllowed(false);
    const bool protectSurvey = error == GPSConnectionError::ConsentRequired && family && family->type == GPSType::ublox;
    const auto outcome = protectSurvey ? GPSReceiverSessionOutcome::None : _connection->sessionEnded(portRemoved);
    const auto failure = GPSReceiverMessages::sessionEnded(outcome, error, detail, portRemoved);
    if (error == GPSConnectionError::ConsentRequired) {
        _history.pause(_scheduler->nowMs());
    } else if (_session) {
        GPSReceiverDiagnostics timings;
        _session->updateTimings(timings);
        _history.failed(_scheduler->nowMs(), failure, detail, timings);
    }
    if (portRemoved) {
        qCDebug(GPSReceiverLog) << "Receiver serial device removed";
    }
    if (protectSurvey) {
        _connection->pause();
        if (effectiveConnectionType() == RTKSettings::Serial && _configuration.serialDevice.trimmed().isEmpty()) {
            _setError(tr("%1 Select this USB device and connect to review the survey.").arg(detail));
        } else {
            _surveyEndpoint = activeEndpoint();
            _setError(detail);
        }
    } else if (outcome == GPSReceiverSessionOutcome::AutoRetrying && error == GPSConnectionError::ConsentRequired && !detail.isEmpty() && family) {
        qCWarning(GPSReceiverLog) << "GPS receiver did not accept configuration";
        _setError(GPSReceiverMessages::consentRefused(detail, family->type));
    } else {
        if (outcome == GPSReceiverSessionOutcome::AutoRetrying || outcome == GPSReceiverSessionOutcome::Retrying) {
            qCWarning(GPSReceiverLog) << "GPS receiver session ended:" << error << detail;
        } else if (outcome == GPSReceiverSessionOutcome::None && !portRemoved) {
            logConnectionError(error, detail);
        }
        _setError(failure.message);
    }
    if (_session) {
        _session->markCorrectionsInterrupted();
    }
    // Releasing registrations and resetting Facts can each trigger a new connection request.
    _retireSession();
}

void GPSReceiver::_onGPSSurveyReport(const GPSSurveyReport& status)
{
    _facts->_setSurvey(status);
    _emitChanges();
}

#ifndef QGC_NO_SERIAL_LINK
void GPSReceiver::_scanSerialPorts()
{
    // Scan before the policy decides: portsEnumerated can trigger a connect or disconnect.
    if (_serialPorts && !hasReceiver() && effectiveConnectionType() == RTKSettings::Serial) {
        (void) _serialPorts->availablePorts();
    }
}

QString GPSReceiver::_serialIdentity(const QString& location) const
{
    const auto port = _serialPorts ? _serialPorts->port(location) : std::nullopt;
    if (!port || port->bootloader) {
        return {};
    }
    return port->physicalDeviceId.isEmpty() ? port->stableName : port->physicalDeviceId;
}

bool GPSReceiver::_ambiguousUsbLink(const QString& device) const
{
    if (!_serialPorts || !device.contains(QStringLiteral("/by-id/"))) {
        return false;
    }
    // A by-id link that once named two receivers can resolve to either one after a restart.
    const QString key = QStringLiteral("GPS/SharedUsb/") + QGCFileHelper::computeHash(device.toUtf8());
    QSettings settings;
    if (settings.contains(key)) {
        return true;
    }
    const auto port = _serialPorts->port(device);
    if (!port || _serialPorts->hasUniqueSerialNumber(device)) {
        return false;
    }
    // Missing serial information can be temporary. Only remember a positively shared identifier.
    if (!port->physicalDeviceId.isEmpty() && !port->physicalDeviceId.startsWith(u'/')) {
        settings.setValue(key, true);
    }
    return true;
}

void GPSReceiver::_pauseForSharedUsbLink()
{
    _connection->pause();
    _surveyEndpoint.clear();
    _setError(tr("USB serial number is shared. Select the receiver's USB port and connect again."));
}

void GPSReceiver::_onSerialPortsEnumerated(const QStringList& devices)
{
    if (_destroying) {
        return;
    }
    if (effectiveConnectionType() == RTKSettings::Serial && (surveyDecisionRequired() || reconnecting()) && _ambiguousUsbLink(_configuration.serialDevice)) {
        // The duplicate may already be gone by the time a pending retry runs.
        _pauseForSharedUsbLink();
        _emitChanges();
    } else if (surveyDecisionRequired() && effectiveConnectionType() == RTKSettings::Serial) {
        if (!devices.contains(_surveyEndpoint) || _serialIdentity(_surveyEndpoint) != _surveyDeviceId) {
            _surveyEndpoint.clear();
            _setError(tr("Receiver changed or unplugged. Connect again to check the survey."));
        }
        // Another port can start or stop sharing the serial number while the decision is pending.
        _emitChanges();
    }
    if (_session && !_session->serialDevice().isEmpty()) {
        const QString& location = _session->serialDevice();
        // Another device can take the old tty between scans while the saved USB path moves to a new one.
        const bool moved = !_serialPorts->isSamePort(_session->serialAlias(), location);
        const auto identity = _serialIdentity(location);
        // Android can first expose a stable name when the user grants USB access during opening.
        if (_surveyDeviceId.isEmpty()) {
            _surveyDeviceId = identity;
        }
        const bool replaced = activeRole() == RTKSettings::ConfiguredBase && identity != _surveyDeviceId;
        const bool removed = moved || replaced || !devices.contains(location);
        const bool ambiguous = _ambiguousUsbLink(_session->serialAlias());
        if (removed) {
            _endSession(GPSConnectionError::DeviceError, {}, true);
        }
        // Keep an unmoved descriptor, but never reopen the link on whichever twin remains.
        // Ending the old session can already have started a new one.
        if (ambiguous && (!removed || !_session)) {
            _pauseForSharedUsbLink();
        }
        if (removed || ambiguous) {
            _emitChanges();
        }
    }
    _updateSerialPortEntries();
    _usePersistentSerialDevice();
}

bool GPSReceiver::serialPortAvailable(const QString& device) const
{
    if (device.isEmpty() || !_serialPorts) {
        return false;
    }
    (void) _serialPorts->availablePorts();
    const std::optional<SerialPortManager::Port> port = _serialPorts->port(device);
    return port && !port->bootloader;
}

QString GPSReceiver::serialPortLabel(const QString& device) const
{
    // Only a USB port on Android is without access while it is not listed: its device is detached, or QGC may not
    // open it. Its address is another one each time the device is attached and its stable name is made of IDs, so
    // neither tells the user which device is meant.
    const bool named = !_serialPorts || _serialPorts->port(device) || _serialPorts->hasAccess(device);
    return named ? _serialLocation(device) : QString();
}

bool GPSReceiver::serialPortAllowed(const QString& device) const
{
    return !_serialPorts || _serialPorts->hasAccess(device);
}

QString GPSReceiver::_serialLocation(const QString& device) const
{
    const std::optional<SerialPortManager::Port> port = _serialPorts ? _serialPorts->port(device) : std::nullopt;
    return port ? port->systemLocation : device.trimmed();
}

QString GPSReceiver::_persistentSerialDevice(const QString& device) const
{
    const QString persistent = _serialPorts->persistentName(device);
    if (persistent != _serialLocation(device)) {
        return persistent;
    }
    // Prefer an unambiguous serial number. Otherwise keep the receiver and its detection history on the socket.
    for (const auto& directory : {QStringLiteral("/by-id"), QStringLiteral("/by-path")}) {
        const auto links = _serialPorts->portLinks(_usbLinkDirectory + directory);
        for (const auto& link : links) {
            if (_serialPorts->isSamePort(link, persistent) && !_ambiguousUsbLink(link)) {
                return link;
            }
        }
    }
    return persistent;
}

void GPSReceiver::_usePersistentSerialDevice()
{
    // Only once the receiver has answered on the port: the system location that an older build saved may be
    // another device's by now. On Android the user has then let QGC open the device, if only after it was saved,
    // and a scan gives the port its stable name.
    if (!_serialPorts || !_session || _session->serialDevice().isEmpty() || !_facts->telemetryAvailable() || _session->awaitingPassiveInput()) {
        return;
    }
    const QString saved = _configuration.serialDevice.trimmed();
    // Not the port of a discovered receiver, which has no saved device and is not given one.
    if (!_serialPorts->isSamePort(saved, _session->serialDevice())) {
        return;
    }
    const QString persistent = _persistentSerialDevice(saved);
    if (persistent != saved) {
        _session->setSerialAlias(persistent);
        emit serialDeviceRenamed(persistent);
    }
}

QStringList GPSReceiver::rtkReceiverPorts(const QString& pending) const
{
    QStringList receivers;
    if (!_serialPorts) {
        return receivers;
    }
    QSet<QString> seenDevices;
    for (const auto& port : _serialPorts->availablePorts()) {
        if (port.boardType != QGCSerialPortInfo::BoardTypeRTKGPS || port.bootloader || _otherReceiverUses(port.systemLocation)) {
            continue;
        }
        // A labelled NMEA interface remains a receiver candidate on composite GPS devices.
        const bool primary = SerialPortManager::isPrimaryInterface(port, seenDevices);
        if ((primary || port.description.contains(QStringLiteral("NMEA"))) && (port.systemLocation == pending || _serialPorts->canReservePort(port.systemLocation))) {
            receivers.append(port.systemLocation);
        }
    }
    return receivers;
}

GPSSerialClaim GPSReceiver::claimSerialPort(const QString& device)
{
    //: Ends the sentence "Cannot connect the link: the serial port is in use by ..."
    const QString owner = tr("the GPS receiver");
    // By the system location, which the session opens. A claim by a name that survives replugging would be on the
    // port that the device comes back as, while the worker of the session that lost it may still hold the claim.
    const QString location = _serialLocation(device);
    GPSSerialClaim claim = _serialPorts ? _serialPorts->reservePort(location, owner) : nullptr;
    if (claim) {
        _serialClaims.insert(location, claim);
    }
    return claim;
}

void GPSReceiver::_updateSerialPortEntries()
{
    // Just after a scan the manager returns that inventory without scanning again.
    const QList<SerialPortManager::Port> available = _serialPorts->availablePorts();
    const bool ambiguous = _ambiguousUsbLink(_configuration.serialDevice);
    QList<GPSSerialPortEntry> entries;
    entries.reserve(available.size());
    for (const auto& port : available) {
        // The USB product string, else the name of a known board.
        const QString name = port.description.trimmed().isEmpty() ? port.boardName : port.description.trimmed();
        //: %1 is a serial device's name, such as u-blox GNSS receiver; %2 its path, such as /dev/ttyACM0 or COM3
        QString label = name.isEmpty() ? port.systemLocation : tr("%1 – %2").arg(name, port.systemLocation);
        if (port.physicalDeviceId.startsWith(QStringLiteral("/sys/"))) {
            label = tr("%1 (USB %2)").arg(label, port.physicalDeviceId.section(u'/', -1));
        }
        if (_serialPorts->isPortReserved(port.systemLocation) && _serialClaims.value(port.systemLocation).expired()) {
            //: %1 is a serial device that another QGroundControl connection, such as a vehicle link, uses
            label = tr("%1 (in use)").arg(label);
        }
        // The port that the saved device names by another name than the one to save it by takes the latter only
        // once the receiver has connected on it. Until then the picker finds its selection by the saved name.
        const bool savedPort = !ambiguous && _serialPorts->isSamePort(_configuration.serialDevice, port.systemLocation);
        entries.append({.value = savedPort ? _configuration.serialDevice : _serialPorts->persistentName(port.systemLocation), .label = label});
    }
    if (entries != _serialPortEntries) {
        _serialPortEntries = std::move(entries);
        emit serialPortEntriesChanged();
    }
}

bool GPSReceiver::connectSerial(const QString& device, GPSType type, uint32_t baudRate, GPSReceiverConnectionOptions options, GPSSerialClaim claim)
{
    if (_ambiguousUsbLink(device)) {
        _pauseForSharedUsbLink();
        return false;
    }
    if (_connection->reconnecting() && type != GPSType::passive && _serialPorts) {
        const auto port = _serialPorts->port(device);
        if (port && port->boardType != QGCSerialPortInfo::BoardTypeUnknown && port->boardType != QGCSerialPortInfo::BoardTypeRTKGPS) {
            _connection->pause();
            _setError(tr("Another device is using the saved GPS port. Select the receiver and connect again."));
            return false;
        }
    }
    const QString endpoint = _serialLocation(device);
    const QString identity = _serialIdentity(endpoint);
    if (options.surveyAction != GPSSurveyAction::Protect && identity != _surveyDeviceId) {
        _surveyEndpoint.clear();
        _setError(tr("Receiver changed or unplugged. Connect again to check the survey."));
        return false;
    }
    _surveyDeviceId = identity;
    return _connectReceiver(
        type, [endpoint, claim = std::move(claim), factory = _serialTransportFactory](GPSCancelToken cancelToken) { return factory(endpoint, std::move(cancelToken)); },
        QStringLiteral("serial:%1").arg(endpoint), baudRate, options, endpoint, device);
}
#endif

bool GPSReceiver::connectTcp(const QString& host, quint16 port, GPSType type, GPSReceiverConnectionOptions options)
{
    const QString endpoint = QStringLiteral("%1:%2").arg(host, QString::number(port));
    return _connectReceiver(
        type, [host, port](GPSCancelToken cancelToken) { return std::make_unique<TCPGPSTransport>(host, port, std::move(cancelToken)); }, tcpReceiverSource(host, port),
        GPSTransport::BRIDGE_BAUDRATE, options, endpoint);
}

bool GPSReceiver::connectUdp(quint16 port, GPSType type)
{
    //: %1 is the local UDP port the receiver's data arrives on
    const QString endpoint = tr("UDP port %1").arg(port);
    return _connectReceiver(
        type, [port](GPSCancelToken cancelToken) { return std::make_unique<UDPGPSTransport>(port, std::move(cancelToken)); }, QStringLiteral("udp:%1").arg(port),
        GPSTransport::BRIDGE_BAUDRATE, {}, endpoint);
}

QList<int> GPSReceiver::serialBaudRates()
{
    QList<int> rates;
#ifndef QGC_NO_SERIAL_LINK
    for (const QString& text : SerialPortManager::supportedBaudRates()) {
        const uint32_t rate = text.toUInt();
        if (gpsValidExplicitBaudRate(rate) && !rates.contains(static_cast<int>(rate))) {
            rates.append(static_cast<int>(rate));
        }
    }
#endif
    return rates;
}

GPSReceiverPresentation GPSReceiver::capabilitiesFor(int role, int manufacturer) const
{
    return gpsReceiverPresentation(role == RTKSettings::ConfiguredBase ? manufacturer : gpsReceiverManufacturerForType(GPSType::passive));
}

bool GPSReceiver::hasReceiver() const
{
    return _session && _session->hasWorker();
}

bool GPSReceiver::canDisconnect() const
{
    return hasReceiver() || reconnecting() || (_connection && _connection->retrySeconds() >= 0);
}

int GPSReceiver::_activeManufacturer() const
{
    return _session ? _session->manufacturer() : 0;
}

int GPSReceiver::activeBaseMode() const
{
    return _session ? _session->baseMode() : -1;
}

QString GPSReceiver::activeEndpoint() const
{
    return _session ? _session->endpoint() : QString();
}

QString GPSReceiver::receiverIdentity() const
{
    return _session ? _session->identity() : QString();
}

QString GPSReceiver::detectedReceiver() const
{
    const std::optional<GPSType> detected = _session ? _session->detectedType() : std::nullopt;
    if (!detected) {
        return {};
    }
    return activeRole() == RTKSettings::Passive ? gpsInputProtocolName(*detected) : gpsReceiverName(*detected);
}

RTKSettings::ReceiverRole GPSReceiver::activeRole() const
{
    return _session ? _session->role() : RTKSettings::ConfiguredBase;
}

bool GPSReceiver::forwardingCorrections() const
{
    return _session && _session->forwardsCorrections();
}

GPSReceiverPresentation GPSReceiver::activePresentation() const
{
    return gpsReceiverPresentation(_activeManufacturer());
}

bool GPSReceiver::surveyIdentityUnverified() const
{
#ifdef QGC_NO_SERIAL_LINK
    return false;
#else
    return surveyDecisionRequired() && effectiveConnectionType() == RTKSettings::Serial && (!_serialPorts || !_serialPorts->hasUniqueSerialNumber(_surveyEndpoint));
#endif
}

bool GPSReceiver::connectReceiver()
{
    return _connectConfigured(GPSSurveyAction::Protect);
}

void GPSReceiver::clearConnectionHistory()
{
    _history = {};
    if (_session) {
        const auto now = _scheduler->nowMs();
        _history.start(now, _session->detectedType().value_or(_session->family()));
        if (_session->ready()) {
            _history.ready(now);
        }
    }
    _emitChanges();
}

QString GPSReceiver::connectionReport() const
{
    const auto& stats = _notified.diagnostics;
    QString state;
    if (stats.uptimeSeconds >= 0) {
        state = stats.messageAgeSeconds < 0 ? tr("Waiting for receiver data") : tr("Connected");
    } else if (_session) {
        state = _session->detecting() ? tr("Detecting") : _session->configuring() ? tr("Configuring") : tr("Connecting");
    } else if (surveyDecisionRequired()) {
        state = tr("Survey decision pending");
    } else {
        state = reconnecting() || stats.retrySeconds >= 0 ? tr("Reconnecting") : tr("Disconnected");
    }
    return state + QLatin1Char('\n') + _history.report(stats, _positionOnly);
}

void GPSReceiver::retryNow()
{
    if (_destroying || _shuttingDown || surveyDecisionRequired() || _connection->retrySeconds() < 0) {
        return;
    }
#ifndef QGC_NO_SERIAL_LINK
    if (_serialPorts && effectiveConnectionType() == RTKSettings::Serial) {
        _serialPorts->rescan();
    }
#endif
    _connection->retryNow();
    _emitChanges();
}

bool GPSReceiver::_connectConfigured(GPSSurveyAction action)
{
    if (_destroying || _shuttingDown) {
        return false;
    }
#ifndef QGC_NO_SERIAL_LINK
    if (action != GPSSurveyAction::Protect && _serialPorts && effectiveConnectionType() == RTKSettings::Serial) {
        // The normal scan may still cache the device that occupied this port when we showed the warning.
        _serialPorts->rescan();
    } else {
        _scanSerialPorts();
    }
#endif
    if (action != GPSSurveyAction::Protect && (!surveyDecisionRequired() || hasReceiver() || reconnecting())) {
        return false;
    }
    const bool allowed = action == GPSSurveyAction::Protect && _persistentChangesAllowed &&
        capabilitiesFor(_configuration.receiverRole, _configuration.baseReceiverManufacturer).persistentConfiguration;
    _setPersistentChangesAllowed(false);
#ifndef QGC_NO_SERIAL_LINK
    const QString device = _configuration.serialDevice.trimmed();
    // The user asked for this connection, so they are asked again for a USB device that they have denied QGC:
    // opening the port asks only once for each time the device is attached. The session keeps trying to open the
    // port for a while, and so opens it once they allow it.
    const bool asked = _serialPorts && !hasReceiver() && effectiveConnectionType() == RTKSettings::Serial && !device.isEmpty() && _serialPorts->requestAccess(device);
    if (asked && !serialPortAvailable(device)) {
        // A device that QGC may not open is listed without the name that survives replugging, so a device saved by
        // that name is not found until the user allows it. An automatic connection that waits for it goes on waiting.
        _setError(tr("Allow QGroundControl to open the receiver's USB device, then connect."));
        _emitChanges();
        return false;
    }
#endif
    const bool connected = _connection->connectConfigured({.allowPersistentChanges = allowed, .surveyAction = action});
    _emitChanges();
    return connected;
}

void GPSReceiver::disconnectReceiver()
{
    if (_destroying) {
        return;
    }
    _setPersistentChangesAllowed(false);
    _surveyEndpoint.clear();
    _connection->disconnectConfigured();
    _emitChanges();
}

void GPSReceiver::startConnectionPolling(std::function<bool()> suspended)
{
    if (_destroying || _shuttingDown) {
        return;
    }
    (void) _pollTask.scheduleRepeating(POLL_INTERVAL, [this, suspended = std::move(suspended)]() {
        if (!suspended || !suspended()) {
            tick();
        }
    });
}

void GPSReceiver::tick()
{
    if (_destroying || _shuttingDown) {
        return;
    }
#ifndef QGC_NO_SERIAL_LINK
    if (_configuration.autoConnect) {
        _scanSerialPorts();
    }
#endif
    _connection->update();
    _emitChanges();
}

bool GPSReceiver::reconnecting() const
{
    return _connection && _connection->reconnecting();
}

std::optional<GPSObservation> GPSReceiver::acceptedPositionObservation(GPSObservation::PositionUse use) const
{
    return _positionHealth->acceptedObservation(use);
}

bool GPSReceiver::_otherReceiverUses(const QString& serialDevice, const QString& sourceInstance) const
{
    if (!_otherReceiver) {
        return false;
    }
    const GPSReceiverSession* const session = _otherReceiver->_session;
    const Configuration& other = _otherReceiver->configuration();
    const bool reserved = !session && _otherReceiver->_positionOnly && other.autoConnect && effectiveConnectionType() == other.effectiveConnectionType();
    if (serialDevice.isEmpty()) {
        // The source includes the transport and the unlocalized address the session actually opened.
        if (session) {
            return session->sourceInstance() == sourceInstance;
        }
        if (!reserved) {
            return false;
        }
        if (effectiveConnectionType() == RTKSettings::Tcp) {
            return tcpReceiverSource(other.tcpHost, other.tcpPort) == sourceInstance;
        }
        return effectiveConnectionType() == RTKSettings::Udp && _configuration.udpPort == other.udpPort;
    }
#ifndef QGC_NO_SERIAL_LINK
    if (!_serialPorts) {
        return false;
    }
    const auto sameDevice = [this, &serialDevice](const QString& device) {
        if (device.isEmpty()) {
            return false;
        }
        if (_serialPorts->isSamePort(device, serialDevice)) {
            return true;
        }
        const auto candidate = _serialPorts->port(serialDevice);
        if (!candidate) {
            return false;
        }
        // A shared stable name resolves to neither port. Discovery must skip both.
        if (candidate->stableName == device) {
            return true;
        }
        const auto saved = _serialPorts->port(device);
        return saved && !saved->physicalDeviceId.isEmpty() && saved->physicalDeviceId == candidate->physicalDeviceId;
    };
    if (session && sameDevice(session->serialDevice())) {
        return true;
    }
    // USB discovery can configure a receiver. Protect the saved position device even when disabled or on a network.
    const bool discovering = _otherReceiver->_positionOnly && _configuration.serialDevice.trimmed().isEmpty();
    return (reserved || discovering) && sameDevice(other.serialDevice);
#else
    return false;
#endif
}

QString GPSReceiver::_detectionKey(bool passive, const QString& sourceInstance, [[maybe_unused]] const QString& serialDevice) const
{
    QString source = sourceInstance;
#ifndef QGC_NO_SERIAL_LINK
    if (!serialDevice.isEmpty() && _serialPorts) {
        const QString identity = _serialIdentity(serialDevice);
        const QString persistent = _persistentSerialDevice(serialDevice);
        if (identity.startsWith(u'/') || (_serialPorts->hasUniqueSerialNumber(serialDevice) && !persistent.contains(QStringLiteral("/by-path/")))) {
            source = QStringLiteral("usb:") + identity;
        } else {
            source = QStringLiteral("serial:") + persistent;
        }
    }
#endif
    const auto group = passive ? QStringLiteral("GPS/Detection/Passive/") : QStringLiteral("GPS/Detection/Base/");
    return group + QGCFileHelper::computeHash(source.toUtf8());
}

bool GPSReceiver::_connectReceiver(GPSType type, GPSReceiverWorker::TransportFactory transportFactory, const QString& sourceInstance, uint32_t baudRate,
                                   GPSReceiverConnectionOptions options, const QString& endpoint, const QString& serialAlias)
{
    if (_positionOnly && type != GPSType::passive) {
        _setError(tr("The position receiver only supports passive input."));
        return false;
    }
    const QString serialDevice = serialAlias.isEmpty() ? QString() : endpoint;
    if (_otherReceiverUses(serialDevice, sourceInstance)) {
        _setError(tr("Choose a different device or network port for each GNSS receiver."));
        return false;
    }
    if (options.surveyAction != GPSSurveyAction::Protect && (endpoint != _surveyEndpoint || (type != GPSType::ublox && type != GPSType::automatic))) {
        _setError(tr("Receiver changed. Connect again to check the survey."));
        return false;
    }
    _surveyEndpoint.clear();
    QString configError;
    GPSReceiverConfig config = gpsReceiverConfigFor(_configuration.base, type, baudRate, options.allowPersistentChanges, &configError);
    config.surveyAction = options.surveyAction;
    if (!configError.isEmpty()) {
        _setError(configError);
        return false;
    }
    // Bind the hint to the endpoint being opened, even if settings change before the worker finishes.
    const bool passive = type == GPSType::passive;
    // Fixed-rate passive links can open without receiving a single frame.
    const QString diagnosticKey = _detectionKey(passive, sourceInstance, serialAlias);
    const QString key = passive && baudRate ? QString() : diagnosticKey;
    const auto previous = type == GPSType::automatic || !baudRate ? previousDetection(key, type) : DetectionHistory{};
    config.preferred = previous.hint;
    _retireSession();
    _setError();
    const RTKSettings::ReceiverRole role = type == GPSType::passive ? RTKSettings::Passive : RTKSettings::ConfiguredBase;
    auto* const session = new GPSReceiverSession(
        ++_sessionCount,
        {.type = type,
         .role = role,
         .forwardsCorrections = !_positionOnly && (role == RTKSettings::ConfiguredBase || _configuration.forwardReceiverRtcm),
         .config = std::move(config),
         .serialDevice = serialDevice,
         .endpoint = endpoint,
         .sourceInstance = sourceInstance},
        _scheduler, this);
    session->setSerialAlias(serialAlias);
    session->registerCorrections(_correctionManager);
    _session = session;
    if (std::exchange(_diagnosticKey, diagnosticKey) != diagnosticKey) {
        _history = {};
    }
    _history.start(_scheduler->nowMs(), type);
    connect(session, &GPSReceiverSession::transportOpened, this, &GPSReceiver::_emitChanges);
    connect(session, &GPSReceiverSession::satelliteInfoUpdated, this, &GPSReceiver::_onSatelliteInfoUpdated);
    connect(session, &GPSReceiverSession::positionUpdated, this, &GPSReceiver::_onPositionUpdated);
    connect(session, &GPSReceiverSession::surveyInStatusUpdated, this, &GPSReceiver::_onGPSSurveyReport);
    connect(session, &GPSReceiverSession::receiverReady, this, [this, session, key](unsigned baud) {
        saveDetection(key, {session->family(), baud});
        _onGPSConnect();
    });
    connect(session, &GPSReceiverSession::baudProgressChanged, this, &GPSReceiver::_emitChanges);
#ifndef QGC_NO_SERIAL_LINK
    connect(session, &GPSReceiverSession::passiveInputConfirmed, this, &GPSReceiver::_usePersistentSerialDevice);
#endif
    connect(session, &GPSReceiverSession::rtcmPositionUpdated, this, &GPSReceiver::_emitChanges);
    connect(session, &GPSReceiverSession::receiverDetected, this, &GPSReceiver::_onReceiverDetected);
    connect(session, &GPSReceiverSession::inputProblem, this, &GPSReceiver::_onInputProblem);
    connect(session, &GPSReceiverSession::ended, this, [this, key, previous](GPSConnectionError error, const QString& detail) {
        if (error == GPSConnectionError::DetectionFailed) {
            saveDetection(key, previous.hint, previous.misses + 1);
        }
        _endSession(error, detail, false);
        _emitChanges();
    });
    if (!session->start(_workerFactory, std::move(transportFactory))) {
        const QString detail = tr("Failed to create the receiver session.");
        const auto failure = GPSReceiverMessages::sessionEnded(GPSReceiverSessionOutcome::None, GPSConnectionError::OpenFailed, detail, false);
        _history.failed(_scheduler->nowMs(), failure, detail, {});
        _retireSession();
        _setError(detail);
        return false;
    }
    _setPersistentChangesAllowed(false);
    return true;
}

void GPSReceiver::_retireSession()
{
    if (auto* const retired = std::exchange(_session, nullptr)) {
        _retiredWorkers.removeIf([](const QPointer<GPSReceiverWorker>& worker) { return worker.isNull(); });
        if (QPointer<GPSReceiverWorker> worker = retired->worker()) {
            _retiredWorkers.append(std::move(worker));
        }
        retired->deleteLater();
        retired->retire();
    }
    if (!_session) {
        _positionHealth->reset();
        if (!_destroying && !_session) {
            _resetStatus();
        }
    }
}

void GPSReceiver::shutdown()
{
    if (_destroying || _shuttingDown) {
        return;
    }
    const QScopedValueRollback shuttingDown(_shuttingDown, true);
    _pollTask.cancel();
    _connection->reset();
    endConnection(false);
    _joinRetiredWorkers();
    _emitChanges();
}

void GPSReceiver::_joinRetiredWorkers()
{
    // At application exit the event loop that deletes finished workers has stopped, so they are joined here.
    const QDeadlineTimer deadline(SHUTDOWN_TIMEOUT);
    for (const QPointer<GPSReceiverWorker>& worker : std::exchange(_retiredWorkers, {})) {
        if (!worker) {
            continue;
        }
        if (worker->wait(deadline)) {
            delete worker.data();
        } else {
            qCWarning(GPSReceiverLog) << "GPS receiver worker did not stop within" << SHUTDOWN_TIMEOUT.count() << "s";
        }
    }
}

void GPSReceiver::endConnection(bool clearError)
{
    _history.pause(_scheduler->nowMs());
    _setPersistentChangesAllowed(false);
    if (clearError) {
        _setError();
    }
    _retireSession();
}

void GPSReceiver::_onSatelliteInfoUpdated(const GPSSatelliteReport& msg)
{
    if (msg.positionUsage) {
        _positionHealth->updateSatellitesUsed(msg.positionUsage->positionTimestampUs, msg.positionUsage->satellitesUsed);
    }
    const int inView = msg.inView.value_or(-1);
    const int used = msg.used.value_or(-1);
    qCDebug(GPSReceiverLog) << QStringLiteral("%1 in view, %2 used").arg(inView).arg(msg.used ? QString::number(used) : QStringLiteral("unknown"));
    _facts->_setSatellites(msg);
    _emitChanges();
}

void GPSReceiver::_onPositionUpdated(const GPSPositionReport& report)
{
    if (gpsFixQualityFromValue(_facts->fixType()->rawValue().toInt()) != report.navigation.fixType) {
        qCDebug(GPSReceiverLog) << "Receiver fix changed:" << report.navigation.fixType;
    }
    GPSReceiverSession* const session = _session;
    _updateOutputOverflow(report.integrity.outputOverflowUs);
    // A Fact observer can stop or replace the session while the report is being applied.
    _facts->_setSolution(report.navigation.fixType, report.integrity);
    if (session && session == _session) {
        _positionHealth->updateObservation(session->observation(report, _scheduler->nowUs()));
    }
    _emitChanges();
}

bool GPSReceiver::_correctionsWithheld() const
{
    return _session && gpsRequiresValidBaseForCorrections(_session->family()) && (!_facts->valid()->rawValue().toBool() || _facts->active()->rawValue().toBool());
}

bool GPSReceiver::surveyOverdue() const
{
    return surveyState(*_facts) == GPSReceiverMessages::SurveyState::Overdue;
}

bool GPSReceiver::fixedBaseMismatch() const
{
    if (!_session) {
        return false;
    }
    const auto check = _session->fixedCheck();
    return (check && check->result == GPSFixedBaseCheck::Result::Implausible) || GPSReceiverMessages::rtcmPositionMismatch(_session->rtcmOffset());
}

QString GPSReceiver::correctionOutputWarning() const
{
    if (!_session || !_facts->telemetryAvailable() || _session->role() != RTKSettings::ConfiguredBase) {
        return {};
    }
    QStringList warnings;
    const auto names = _session->unexpectedConstellations();
    if (!names.isEmpty()) {
        //: %1 lists the satellite constellations disabled in the base's RTCM output settings.
        warnings << tr("The base is still sending observations for %1 despite the correction settings.").arg(names.join(QStringLiteral(", ")));
    }
    if (_session->unexpectedMsmFormat()) {
        warnings << (_session->compactObservations() ? tr("The base is still sending MSM7 observations with MSM4 selected.")
                                                     : tr("The base is still sending MSM4 observations with MSM7 selected."));
    }
    return warnings.join(QLatin1Char('\n'));
}

QString GPSReceiver::statusText() const
{
    if (_session && !_session->baudProgress().isEmpty()) {
        return _session->baudProgress();
    }
    if (_session && _session->configuring()) {
        return tr("Configuring receiver...");
    }
    if (surveyDecisionRequired()) {
        return tr("Connection paused. Review the existing survey.");
    }
    if (_connection && _connection->waitingForPort()) {
        return tr("Waiting for USB receiver...");
    }
    if (const int seconds = _notified.diagnostics.retrySeconds; seconds >= 0) {
        return seconds ? tr("Retrying in %1 s").arg(seconds) : tr("Waiting to retry...");
    }
    return GPSReceiverMessages::receiverStatus(
        {.configured = _facts->telemetryAvailable(),
         .hasReceiver = hasReceiver(),
         .identifying = _session && _session->detecting(),
         .reconnecting = reconnecting(),
         .role = activeRole(),
         .forwardingCorrections = forwardingCorrections(),
         .baseMode = activeBaseMode(),
         .family = _session ? _session->family() : GPSType::automatic,
         .fixedCheck = _session ? _session->fixedCheck() : std::nullopt,
         .rtcmOffset = _session ? _session->rtcmOffset() : std::nullopt,
         .survey = surveyState(*_facts),
         .correctionsWithheld = _correctionsWithheld()});
}

QString GPSReceiver::summaryLabel() const
{
    if (hasReceiver() && activeRole() == RTKSettings::ConfiguredBase) {
        if (fixedBaseMismatch()) {
            return tr("Check site", "Fixed base differs from receiver position");
        }
        if (activeBaseMode() != static_cast<int>(BaseModeDefinition::Mode::BaseFixed) && _facts->active()->rawValue().toBool()) {
            if (surveyOverdue()) {
                return tr("Overdue", "Survey-In still exceeds the accuracy limit");
            }
            return tr("Survey", "Base survey-in in progress");
        }
        return _correctionsWithheld() ? tr("Waiting", "Base corrections withheld until the position is valid") : tr("Base");
    }
    return GPSReceiverMessages::fixLabel(gpsFixQualityFromValue(_facts->fixType()->rawValue().toInt()));
}
