#include "GPSReceiver.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QScopedValueRollback>
#include <QtNetwork/QHostAddress>

#include "GPSCorrectionManager.h"
#include "GPSReceiverBluetooth.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverConnectionPolicy.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverFactGroup.h"
#include "GPSReceiverMemory.h"
#include "GPSReceiverMessages.h"
#include "GPSReceiverRecorder.h"
#include "GPSReceiverSerialPorts.h"
#include "GPSReceiverSession.h"
#include "GPSSiteAveraging.h"
#include "GPSSolutionHistory.h"
#include "GPSSourceHealth.h"
#include "PositionManager.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"
#include "SettingsManager.h"
#include "TCPGPSTransport.h"
#include "UDPGPSTransport.h"
#include "UnitsSettings.h"

QGC_LOGGING_CATEGORY(GPSReceiverLog, "GPS.Receiver.GPSReceiver")

namespace {

QString bluetoothReceiverSource(const QString& address)
{
    return QStringLiteral("bluetooth:%1").arg(address);
}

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
    case GPSConnectionError::PermissionDenied:
    case GPSConnectionError::OpenFailed:
        qCWarning(GPSReceiverLog) << "Failed to open GPS receiver transport:" << detail;
        break;
    case GPSConnectionError::DetectionFailed:
        qCWarning(GPSReceiverLog) << "GPS receiver detection failed:" << detail;
        break;
    case GPSConnectionError::ConfigFailed:
    case GPSConnectionError::ConsentRequired:
    case GPSConnectionError::DifferentReceiver:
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
    , _bluetooth(dependencies.bluetooth ? dependencies.bluetooth : new GPSReceiverBluetooth(this))
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _positionHealth(new GPSSourceHealth(this, _scheduler))
    , _outputOverflowTask(_scheduler, this)
    , _pollTask(_scheduler, this)
    , _serial(new GPSReceiverSerialPorts(dependencies.serialPorts, this))
    , _siteAveraging(new GPSSiteAveraging(this))
    , _recorder(new GPSReceiverRecorder(this))
    , _solutionHistory(new GPSSolutionHistory(_scheduler, this))
{
    qCDebug(GPSReceiverLog) << this;
    connect(_positionHealth, &GPSSourceHealth::satellitesChanged, this, &GPSReceiver::satellitesTextChanged);
    // A silent receiver stays connected, so its last solution must not remain on display.
    connect(_positionHealth, &GPSSourceHealth::positionChanged, this, [this]() {
        if (_positionHealth->state() == GPSSourceHealth::State::Stale) {
            _clearStaleSolution();
        }
    });
    connect(_recorder, &GPSReceiverRecorder::changed, this, [this]() {
        if (_session) {
            _session->setReportsData(_recorder->active());
        }
    });
    _connection = std::make_unique<GPSReceiverConnectionPolicy>(static_cast<GPSReceiverConnector&>(*this), _configuration, _scheduler);
    _facts = new GPSReceiverFactGroup(this);
    if (auto* const units = SettingsManager::instance()->unitsSettings()) {
        connect(units->horizontalDistanceUnits(), &Fact::rawValueChanged, this, &GPSReceiver::_emitChanges);
        connect(units->verticalDistanceUnits(), &Fact::rawValueChanged, this, &GPSReceiver::_emitChanges);
    }
    _notified.receiver = _receiverState();
    connect(_serial, &GPSReceiverSerialPorts::enumerated, this, &GPSReceiver::_onSerialPortsEnumerated);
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
    const bool deviceChanged = previous.serialDevice != _configuration.serialDevice;
    // Another name of the port that the device was saved by is the same connection: the saved device takes the
    // persistent name of its port while the receiver is connected on it.
    if (_serial->samePort(previous.serialDevice, _configuration.serialDevice)) {
        previous.serialDevice = _configuration.serialDevice;
    }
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
    // The entry of the port that the saved device names goes by that name.
    if (deviceChanged && !_serial->entries().isEmpty()) {
        _updateSerialPortEntries();
    }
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

bool GPSReceiver::bluetoothSupported() const
{
    return _bluetooth->supported();
}

GPSBluetoothDiscovery* GPSReceiver::bluetoothDiscovery()
{
    return _bluetooth->discovery();
}

bool GPSReceiver::bluetoothReady() const
{
    return bluetoothSupported() && GPSReceiverBluetooth::validAddress(_configuration.bluetoothAddress);
}

bool GPSReceiver::connectionSupported() const
{
    if (effectiveConnectionType() == RTKSettings::Bluetooth) {
        return bluetoothSupported();
    }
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
    if (effectiveConnectionType() == RTKSettings::Bluetooth && !bluetoothReady()) {
        return false;
    }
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
    return {.hasReceiver = _hasReceiverWorker(),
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
            .takesCorrections = takesCorrections(),
            .canSetUpPosition = canSetUpPosition(),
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
    const QString age = correctionAge();
    const QString useWarning = correctionUseWarning();
    if (_notified.correctionAge != age || _notified.correctionUseWarning != useWarning) {
        _notified.correctionAge = age;
        _notified.correctionUseWarning = useWarning;
        emit correctionUseChanged();
    }
    const QString label = summaryLabel();
    if (std::exchange(_notified.summaryLabel, label) != label) {
        emit summaryLabelChanged();
    }
}

void GPSReceiver::_resetStatus()
{
    _outputOverflowUs = 0;
    _positionSetupError.clear();
    _inputProblem = GPSInputProblem::None;
    _clearOutputOverflowWarning();
    _updateCorrectionUse({});
    _siteAveraging->reset();
    _facts->_reset();
}

void GPSReceiver::_clearOutputOverflowWarning()
{
    _outputOverflowTask.cancel();
    _outputOverflowWarning.clear();
}

void GPSReceiver::_addToSolutionHistory(const GPSNavigationValues& navigation, const GPSObservation& observation)
{
    // Many receivers stop at this count in NMEA GGA, however many satellites they use.
    constexpr int GGA_SATELLITE_LIMIT = 12;
    GPSSolutionReading reading{.fixType = navigation.fixType};
    // A held position has the accuracy it was given, not a measured one. The observation's own accuracy can be
    // an estimate from the DOP, which does not improve with an RTK fix.
    if (observation.hasNavigationSolution() && navigation.fixType != GPSFixQuality::Static && navigation.horizontalAccuracyMeters > 0) {
        reading.accuracyMeters = navigation.horizontalAccuracyMeters;
    }
    std::optional<int> used = observation.satellitesUsed;
    if (!used || *used == GGA_SATELLITE_LIMIT) {
        used = (std::max) (used, _positionHealth->satellites().used);
    }
    if (used) {
        reading.satellitesUsed = *used;
    }
    int signalCount = 0;
    int strength = 0;
    for (const GPSSatellite& satellite : _facts->satellites()) {
        if (satellite.used() && satellite.signalDbHz) {
            ++signalCount;
            strength += satellite.signalDbHz;
        }
    }
    if (signalCount) {
        reading.signalDbHz = static_cast<double>(strength) / signalCount;
    }
    if (_correctionManager && _correctionManager->state() != GPSCorrectionManager::State::Inactive) {
        reading.correctionBytesPerSecond = static_cast<double>(_correctionManager->selectedBytesPerSecond());
    }
    _solutionHistory->add(reading);
}

void GPSReceiver::_clearStaleSolution()
{
    _siteAveraging->interrupt();
    _facts->_clearSolution();
    _updateCorrectionUse({});
    _positionHealth->updateSatellites({});
    _emitChanges();
}

QString GPSReceiver::errorMessage() const
{
    const QString& problem = _errorMessage.isEmpty() ? _outputOverflowWarning : _errorMessage;
    if (_positionSetupError.isEmpty() || problem.isEmpty()) {
        return _positionSetupError + problem;
    }
    return _positionSetupError + QLatin1Char('\n') + problem;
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

void GPSReceiver::_updateCorrectionUse(const GPSNavigationValues& navigation)
{
    using Fix = GPSFixQuality;
    _correctionAge = navigation.correctionAge;
    const Fix fix = navigation.fixType;
    // Some receivers report a corrected fix without the age.
    const bool corrected = _correctionAge ? _correctionAge->minimumSeconds < std::chrono::duration<double>(CORRECTION_USE_TIMEOUT).count() : fix != Fix::Fix2D && fix != Fix::Fix3D;
    if (corrected || fix < Fix::Fix2D) {
        _uncorrectedSinceMs.reset();
    } else if (!_uncorrectedSinceMs) {
        _uncorrectedSinceMs = _scheduler->nowMs();
    }
}

QString GPSReceiver::correctionAge() const
{
    return _correctionAge ? GPSReceiverMessages::correctionAge(*_correctionAge) : QString();
}

QString GPSReceiver::correctionUseWarning() const
{
    if (!_session || !_uncorrectedSinceMs || _session->correctionsSentFor() < CORRECTION_USE_TIMEOUT ||
        std::chrono::milliseconds(_scheduler->nowMs() - *_uncorrectedSinceMs) < CORRECTION_USE_TIMEOUT) {
        return {};
    }
    return tr("The receiver is not using the corrections it is sent. Check that it accepts RTCM 3 on this connection, and that the corrections come from a base nearby.");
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
    _usePersistentSerialDevice();
}

void GPSReceiver::_onDetectionChanged()
{
    const auto detected = _session->detectedType();
    _history.detected(detected.value_or(_session->family()));
    _setPersistentChangesAllowed(false);
    if (activeRole() == RTKSettings::Passive) {
        // Keep the last overflow receipt so returning to UBX cannot replay the same warning.
        _clearOutputOverflowWarning();
        _facts->_clearSolution();
        _updateCorrectionUse({});
        if (detected) {
            _positionHealth->updateSatellites({});
        } else {
            _positionHealth->reset();
        }
    }
    _emitChanges();
}

void GPSReceiver::_onInputProblem(GPSInputProblem problem)
{
    _inputProblem = problem;
    if (problem == GPSInputProblem::None) {
        _positionSetupError.clear();
    }
    _setError(GPSReceiverMessages::inputProblem(problem, _session ? _session->detectedType() : std::nullopt, activeEndpoint(), forwardingCorrections(), _positionOnly));
    _emitChanges();
}

void GPSReceiver::_endSession(GPSConnectionError error, const QString& detail, bool portRemoved)
{
    // The family an Automatic session detected, else the selected one.
    const auto* family = _session ? gpsReceiverDescriptorForManufacturer(_session->manufacturer()) : nullptr;
    _setPersistentChangesAllowed(false);
    const bool protectSurvey = error == GPSConnectionError::ConsentRequired && family && family->type == GPSType::ublox;
    const bool differentReceiver = error == GPSConnectionError::DifferentReceiver;
    const auto outcome = protectSurvey || differentReceiver ? GPSReceiverSessionOutcome::None : _connection->sessionEnded(error, portRemoved);
    const bool consentRefused = error == GPSConnectionError::ConsentRequired && !detail.isEmpty() && family &&
        (outcome == GPSReceiverSessionOutcome::AutoRetrying || outcome == GPSReceiverSessionOutcome::Retrying);
    const auto failure = GPSReceiverMessages::sessionEnded(outcome, error, detail, portRemoved);
    if (error == GPSConnectionError::ConsentRequired || differentReceiver) {
        _history.pause(_scheduler->nowMs());
    } else if (_session) {
        GPSReceiverDiagnostics timings;
        _session->updateTimings(timings);
        _history.failed(_scheduler->nowMs(), failure, detail, timings);
    }
    if (portRemoved) {
        qCDebug(GPSReceiverLog) << "Receiver serial device removed";
    }
    if (differentReceiver) {
        // Connecting again is the user's confirmation.
        _connection->pause();
        _setError(detail);
    } else if (protectSurvey) {
        _connection->pause();
        if (effectiveConnectionType() == RTKSettings::Serial && _configuration.serialDevice.trimmed().isEmpty()) {
            _setError(tr("%1 Select this USB device and connect to review the survey.").arg(detail));
        } else {
            _surveyEndpoint = activeEndpoint();
            _setError(detail);
        }
    } else if (consentRefused) {
        if (outcome == GPSReceiverSessionOutcome::Retrying) {
            // The saved receiver needs what only the user can allow. Discovery goes on, as it can find another one.
            _connection->pause();
        }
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

void GPSReceiver::_scanSerialPorts()
{
    // Scan before the policy decides: a scan can trigger a connect or disconnect.
    if (!hasReceiver() && effectiveConnectionType() == RTKSettings::Serial) {
        _serial->scan();
    }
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
    if (effectiveConnectionType() == RTKSettings::Serial && (surveyDecisionRequired() || reconnecting()) && _serial->sharedUsbLink(_configuration.serialDevice)) {
        // The duplicate may already be gone by the time a pending retry runs.
        _pauseForSharedUsbLink();
        _emitChanges();
    } else if (surveyDecisionRequired() && effectiveConnectionType() == RTKSettings::Serial) {
        if (!devices.contains(_surveyEndpoint) || _serial->identity(_surveyEndpoint) != _surveyDeviceId) {
            _surveyEndpoint.clear();
            _setError(tr("Receiver changed or unplugged. Connect again to check the survey."));
        }
        // Another port can start or stop sharing the serial number while the decision is pending.
        _emitChanges();
    }
    if (_session && !_session->serialDevice().isEmpty()) {
        const QString& location = _session->serialDevice();
        // Another device can take the old tty between scans while the saved USB path moves to a new one.
        const bool moved = !_serial->samePort(_session->serialAlias(), location);
        const auto identity = _serial->identity(location);
        // Android can first expose a stable name when the user grants USB access during opening.
        if (_surveyDeviceId.isEmpty()) {
            _surveyDeviceId = identity;
        }
        const bool replaced = activeRole() == RTKSettings::ConfiguredBase && identity != _surveyDeviceId;
        const bool removed = moved || replaced || !devices.contains(location);
        const bool ambiguous = _serial->sharedUsbLink(_session->serialAlias());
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
    return _serial->available(device);
}

QString GPSReceiver::serialPortLabel(const QString& device) const
{
    return _serial->label(device);
}

bool GPSReceiver::serialPortAllowed(const QString& device) const
{
    return _serial->allowed(device);
}

QStringList GPSReceiver::rtkReceiverPorts(const QString& pending) const
{
    return _serial->rtkReceiverPorts(pending, [this](const QString& location) { return _otherReceiverUses(location); });
}

GPSSerialClaim GPSReceiver::claimSerialPort(const QString& device)
{
    return _serial->claim(device);
}

void GPSReceiver::_usePersistentSerialDevice()
{
    // Only once the receiver has answered on the port: the system location that an older build saved may be
    // another device's by now. On Android the user has then let QGC open the device, if only after it was saved,
    // and a scan gives the port its stable name.
    if (!_session || _session->serialDevice().isEmpty() || !_facts->telemetryAvailable() || _session->awaitingPassiveInput()) {
        return;
    }
    const QString saved = _configuration.serialDevice.trimmed();
    // Not the port of a discovered receiver, which has no saved device and is not given one.
    if (!_serial->samePort(saved, _session->serialDevice())) {
        return;
    }
    const QString persistent = _serial->persistentName(saved);
    if (persistent != saved) {
        _session->setSerialAlias(persistent);
        emit serialDeviceRenamed(persistent);
    }
}

void GPSReceiver::_updateSerialPortEntries()
{
    if (_serial->updateEntries(_configuration.serialDevice)) {
        emit serialPortEntriesChanged();
    }
}

bool GPSReceiver::connectSerial(const QString& device, GPSType type, uint32_t baudRate, GPSReceiverConnectionOptions options, GPSSerialClaim claim)
{
    if (_serial->sharedUsbLink(device)) {
        _pauseForSharedUsbLink();
        return false;
    }
    if (_connection->reconnecting() && type != GPSType::passive && _serial->otherBoard(device)) {
        _connection->pause();
        _setError(tr("Another device is using the saved GPS port. Select the receiver and connect again."));
        return false;
    }
    const QString endpoint = _serial->location(device);
    const QString identity = _serial->identity(endpoint);
    if (options.surveyAction != GPSSurveyAction::Protect && identity != _surveyDeviceId) {
        _surveyEndpoint.clear();
        _setError(tr("Receiver changed or unplugged. Connect again to check the survey."));
        return false;
    }
    _surveyDeviceId = identity;
    const auto openPort = [&] { return _serial->transportFactory(endpoint, std::move(claim)); };
    return _connectReceiver(type, openPort, QStringLiteral("serial:%1").arg(endpoint), baudRate, options, endpoint, device);
}

bool GPSReceiver::connectBluetooth(GPSType type, GPSReceiverConnectionOptions options)
{
    const QString address = _configuration.bluetoothAddress;
    const QString name = _configuration.bluetoothName.trimmed();
    if (!bluetoothReady()) {
        _setError(bluetoothSupported() ? tr("Select a Bluetooth receiver.") : tr("Bluetooth serial receivers are not supported on this platform."));
        return false;
    }
    const auto reserveDevice = [&] {
        auto factory = _bluetooth->transportFactory(address, name);
        if (!factory) {
            _setError(tr("The Bluetooth device is in use. Disconnect the other link or GNSS receiver first."));
        }
        return factory;
    };
    const QString endpoint = name.isEmpty() ? address : QStringLiteral("%1 (%2)").arg(name, address);
    return _connectReceiver(type, reserveDevice, bluetoothReceiverSource(address), GPSTransport::BRIDGE_BAUDRATE, options, endpoint);
}

bool GPSReceiver::connectTcp(const QString& host, quint16 port, GPSType type, GPSReceiverConnectionOptions options)
{
    const QString endpoint = QStringLiteral("%1:%2").arg(host, QString::number(port));
    const auto transport = [host, port](GPSCancelToken cancelToken) { return std::make_unique<TCPGPSTransport>(host, port, std::move(cancelToken)); };
    return _connectReceiver(type, [&] { return transport; }, tcpReceiverSource(host, port), GPSTransport::BRIDGE_BAUDRATE, options, endpoint);
}

bool GPSReceiver::connectUdp(quint16 port, GPSType type)
{
    //: %1 is the local UDP port the receiver's data arrives on
    const QString endpoint = tr("UDP port %1").arg(port);
    const auto transport = [port](GPSCancelToken cancelToken) { return std::make_unique<UDPGPSTransport>(port, std::move(cancelToken)); };
    return _connectReceiver(type, [&] { return transport; }, QStringLiteral("udp:%1").arg(port), GPSTransport::BRIDGE_BAUDRATE, {}, endpoint);
}

QList<int> GPSReceiver::serialBaudRates()
{
    return GPSReceiverSerialPorts::baudRates();
}

bool GPSReceiver::serialSupported() const
{
    return GPSReceiverSerialPorts::supported();
}

QList<GPSSerialPortEntry> GPSReceiver::serialPortEntries() const
{
    return _serial->entries();
}

GPSReceiverPresentation GPSReceiver::capabilitiesFor(int role, int manufacturer) const
{
    return gpsReceiverPresentation(role == RTKSettings::ConfiguredBase ? manufacturer : gpsReceiverManufacturerForType(GPSType::passive));
}

bool GPSReceiver::_hasReceiverWorker() const
{
    return _session && _session->hasWorker();
}

bool GPSReceiver::canDisconnect() const
{
    return _hasReceiverWorker() || _restartPending || reconnecting() || (_connection && _connection->retrySeconds() >= 0);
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

QString GPSReceiver::satellitesText() const
{
    return _positionHealth->satellites().text();
}

RTKSettings::ReceiverRole GPSReceiver::activeRole() const
{
    return _session ? _session->role() : RTKSettings::ConfiguredBase;
}

bool GPSReceiver::forwardingCorrections() const
{
    return _session && _session->forwardsCorrections();
}

bool GPSReceiver::takesCorrections() const
{
    return _session && _session->receivesCorrections() && _facts->telemetryAvailable();
}

GPSReceiverPresentation GPSReceiver::activePresentation() const
{
    return gpsReceiverPresentation(_activeManufacturer());
}

bool GPSReceiver::canSetUpPosition() const
{
    // A receiver whose RTCM is forwarded may be a base set up on purpose, which this would end.
    if (!_hasReceiverWorker() || !_session->ready() || activeRole() != RTKSettings::Passive || forwardingCorrections() || effectiveConnectionType() == RTKSettings::Udp ||
        _session->detectedType() == GPSType::septentrio) {
        return false;
    }
    const bool noPosition = _inputProblem != GPSInputProblem::None && _inputProblem != GPSInputProblem::NotGNSS;
    return noPosition || gpsFixQualityFromValue(_facts->fixType()->rawValue().toInt()) == GPSFixQuality::Static;
}

bool GPSReceiver::surveyIdentityUnverified() const
{
    return surveyDecisionRequired() && effectiveConnectionType() == RTKSettings::Serial && !_serial->hasUniqueSerialNumber(_surveyEndpoint);
}

bool GPSReceiver::connectReceiver()
{
    return _connectConfigured(GPSSurveyAction::Protect);
}

bool GPSReceiver::setUpPosition()
{
    if (!canSetUpPosition()) {
        return false;
    }
    _restart(true);
    return true;
}

void GPSReceiver::_restart(bool setUpPosition)
{
    disconnectReceiver();
    _restartPending = true;
    _connectOnceReleased(setUpPosition);
    _emitChanges();
}

void GPSReceiver::_connectOnceReleased(bool setUpPosition)
{
    if (!_restartPending) {
        return;
    }
    // Any earlier session can still hold the connection, not only the one that the restart ended.
    const auto releasing = std::ranges::find_if(_retiredWorkers, [](const QPointer<GPSReceiverWorker>& worker) { return !worker.isNull(); });
    if (releasing != _retiredWorkers.cend()) {
        connect(releasing->data(), &QObject::destroyed, this, [this, setUpPosition]() { _connectOnceReleased(setUpPosition); }, Qt::QueuedConnection);
        return;
    }
    const auto reconnect = [this, setUpPosition]() {
        if (_restartPending) {
            (void) _connectConfigured(GPSSurveyAction::Protect, setUpPosition);
        }
    };
    if (effectiveConnectionType() == RTKSettings::Bluetooth) {
        _bluetooth->afterRelease(_configuration.bluetoothAddress, this, reconnect);
    } else {
        reconnect();
    }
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
    if (effectiveConnectionType() == RTKSettings::Serial) {
        _serial->rescan();
    }
    _connection->retryNow();
    _emitChanges();
}

bool GPSReceiver::_connectConfigured(GPSSurveyAction action, bool setUpPosition)
{
    _restartPending = false;
    if (_destroying || _shuttingDown) {
        return false;
    }
    if (action != GPSSurveyAction::Protect && effectiveConnectionType() == RTKSettings::Serial) {
        // The normal scan may still cache the device that occupied this port when we showed the warning.
        _serial->rescan();
    } else {
        _scanSerialPorts();
    }
    if (action != GPSSurveyAction::Protect && (!surveyDecisionRequired() || hasReceiver() || reconnecting())) {
        return false;
    }
    const bool allowed = action == GPSSurveyAction::Protect && _persistentChangesAllowed &&
        capabilitiesFor(_configuration.receiverRole, _configuration.baseReceiverManufacturer).persistentConfiguration;
    _setPersistentChangesAllowed(false);
    const QString device = _configuration.serialDevice.trimmed();
    // The user asked for this connection, so they are asked again for a USB device that they have denied QGC:
    // opening the port asks only once for each time the device is attached. The session keeps trying to open the
    // port for a while, and so opens it once they allow it.
    const bool asked = !hasReceiver() && effectiveConnectionType() == RTKSettings::Serial && !device.isEmpty() && _serial->requestAccess(device);
    if (asked && !serialPortAvailable(device)) {
        // A device that QGC may not open is listed without the name that survives replugging, so a device saved by
        // that name is not found until the user allows it. An automatic connection that waits for it goes on waiting.
        _setError(tr("Allow QGroundControl to open the receiver's USB device, then connect."));
        _emitChanges();
        return false;
    }
    const bool connected = _connection->connectConfigured({.allowPersistentChanges = allowed, .surveyAction = action, .setUpPosition = setUpPosition});
    _emitChanges();
    return connected;
}

void GPSReceiver::disconnectReceiver()
{
    if (_destroying) {
        return;
    }
    _restartPending = false;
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
    if (_configuration.autoConnect) {
        _scanSerialPorts();
    }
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
        if (effectiveConnectionType() == RTKSettings::Bluetooth) {
            return bluetoothReceiverSource(other.bluetoothAddress) == sourceInstance;
        }
        if (effectiveConnectionType() == RTKSettings::Tcp) {
            return tcpReceiverSource(other.tcpHost, other.tcpPort) == sourceInstance;
        }
        return effectiveConnectionType() == RTKSettings::Udp && _configuration.udpPort == other.udpPort;
    }
    if (session && _serial->sameDevice(session->serialDevice(), serialDevice)) {
        return true;
    }
    // USB discovery can configure a receiver. Protect the saved position device even when disabled or on a network.
    const bool discovering = _otherReceiver->_positionOnly && _configuration.serialDevice.trimmed().isEmpty();
    return (reserved || discovering) && _serial->sameDevice(other.serialDevice, serialDevice);
}

GPSReceiverMemory GPSReceiver::_memory(bool passive, const QString& sourceInstance, const QString& serialDevice) const
{
    const QString source = serialDevice.isEmpty() ? QString() : _serial->detectionSource(serialDevice);
    return {source.isEmpty() ? sourceInstance : source, passive};
}

std::optional<GPSReceiverConfig> GPSReceiver::_validatedConfig(GPSType type, const QString& sourceInstance, uint32_t baudRate, GPSReceiverConnectionOptions options,
                                                               const QString& endpoint, const QString& serialDevice)
{
    if (_positionOnly && type != GPSType::passive) {
        _setError(tr("The position receiver only supports passive input."));
        return std::nullopt;
    }
    if (_otherReceiverUses(serialDevice, sourceInstance)) {
        _setError(tr("Choose a different device or network port for each GNSS receiver."));
        return std::nullopt;
    }
    if (options.surveyAction != GPSSurveyAction::Protect && (endpoint != _surveyEndpoint || (type != GPSType::ublox && type != GPSType::automatic))) {
        _setError(tr("Receiver changed. Connect again to check the survey."));
        return std::nullopt;
    }
    QString configError;
    GPSReceiverConfig config = gpsReceiverConfigFor(_configuration.base, type, baudRate, options.allowPersistentChanges, &configError);
    if (!configError.isEmpty()) {
        _surveyEndpoint.clear();
        _setError(configError);
        return std::nullopt;
    }
    config.surveyAction = options.surveyAction;
    return config;
}

bool GPSReceiver::_connectReceiver(GPSType type, const std::function<GPSReceiverWorker::TransportFactory()>& createFactory, const QString& sourceInstance, uint32_t baudRate,
                                   GPSReceiverConnectionOptions options, const QString& endpoint, const QString& serialAlias)
{
    auto config = _validatedConfig(type, sourceInstance, baudRate, options, endpoint, serialAlias.isEmpty() ? QString() : endpoint);
    if (!config) {
        return false;
    }
    auto transportFactory = createFactory();
    if (!transportFactory) {
        return false;
    }
    _surveyEndpoint.clear();
    // Bind the hint to the endpoint being opened, even if settings change before the worker finishes.
    const bool passive = type == GPSType::passive;
    const GPSReceiverMemory memory = _memory(passive, sourceInstance, serialAlias);
    const auto previous = type == GPSType::automatic || !baudRate ? memory.detection(type) : GPSReceiverMemory::Detection{};
    config->preferred = previous.hint;
    config->setUpPosition = passive && options.setUpPosition;
    if (!passive && _connection->reconnecting()) {
        // A receiver without a serial number is only known by its USB port, where another one may be plugged in now.
        config->expected = memory.base(type);
    }
    _retireSession();
    _setError();
    const RTKSettings::ReceiverRole role = type == GPSType::passive ? RTKSettings::Passive : RTKSettings::ConfiguredBase;
    auto* const session = new GPSReceiverSession(
        ++_sessionCount,
        {.type = type,
         .role = role,
         .forwardsCorrections = !_positionOnly && (role == RTKSettings::ConfiguredBase || _configuration.forwardReceiverRtcm),
         .receivesCorrections = passive && _configuration.sendCorrections && effectiveConnectionType() != RTKSettings::Udp,
         .config = std::move(*config),
         .serialDevice = serialAlias.isEmpty() ? QString() : endpoint,
         .endpoint = endpoint,
         .sourceInstance = sourceInstance},
        _scheduler, this);
    session->setSerialAlias(serialAlias);
    session->setReportsData(_recorder->active());
    connect(session, &GPSReceiverSession::dataReceived, _recorder, &GPSReceiverRecorder::write);
    session->registerCorrections(_correctionManager);
    _session = session;
    if (std::exchange(_diagnosticKey, memory.detectionKey()) != memory.detectionKey()) {
        _history = {};
        _solutionHistory->clear();
    }
    _history.start(_scheduler->nowMs(), type);
    connect(session, &GPSReceiverSession::transportOpened, this, &GPSReceiver::_emitChanges);
    connect(session, &GPSReceiverSession::satelliteInfoUpdated, this, &GPSReceiver::_onSatelliteInfoUpdated);
    connect(session, &GPSReceiverSession::positionUpdated, this, &GPSReceiver::_onPositionUpdated);
    connect(session, &GPSReceiverSession::surveyInStatusUpdated, this, &GPSReceiver::_onGPSSurveyReport);
    connect(session, &GPSReceiverSession::receiverReady, this, [this, session, memory, passive, baudRate](unsigned baud) {
        // Fixed-rate passive links can open without receiving a single frame.
        if (!passive || !baudRate) {
            memory.saveDetection({session->family(), baud});
        }
        if (!passive) {
            memory.saveBase({session->family(), session->identity()});
            if (!_serial->entries().isEmpty()) {
                _updateSerialPortEntries();
            }
        }
        _onGPSConnect();
    });
    connect(session, &GPSReceiverSession::baudProgressChanged, this, &GPSReceiver::_emitChanges);
    connect(session, &GPSReceiverSession::passiveInputConfirmed, this, &GPSReceiver::_usePersistentSerialDevice);
    connect(session, &GPSReceiverSession::rtcmPositionUpdated, this, &GPSReceiver::_emitChanges);
    connect(session, &GPSReceiverSession::detectionChanged, this, &GPSReceiver::_onDetectionChanged);
    connect(session, &GPSReceiverSession::inputProblem, this, &GPSReceiver::_onInputProblem);
    connect(session, &GPSReceiverSession::positionSetupFinished, this, [this](const QString& error) {
        if (!error.isEmpty()) {
            //: %1 is the reason, such as "No u-blox receiver answered at 38400 baud"
            _positionSetupError = tr("Could not set up the receiver to report its position: %1.").arg(error);
        }
        _emitChanges();
    });
    connect(session, &GPSReceiverSession::ended, this, [this, memory, previous](GPSConnectionError error, const QString& detail) {
        if (error == GPSConnectionError::DetectionFailed) {
            memory.detectionMissed(previous);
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
    _restartPending = false;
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
    _positionHealth->updateSatellites(GPSSatelliteSummary::fromReport(msg));
    _emitChanges();
}

void GPSReceiver::_onPositionUpdated(const GPSPositionReport& report)
{
    if (gpsFixQualityFromValue(_facts->fixType()->rawValue().toInt()) != report.navigation.fixType) {
        qCDebug(GPSReceiverLog) << "Receiver fix changed:" << report.navigation.fixType;
    }
    GPSReceiverSession* const session = _session;
    if (report.navigation.fixType != GPSFixQuality::Static && report.navigation.fixType > GPSFixQuality::NoFix) {
        _positionSetupError.clear();
    }
    _updateOutputOverflow(report.integrity.outputOverflowUs);
    _updateCorrectionUse(report.navigation);
    // A Fact observer can stop or replace the session while the report is being applied.
    _facts->_setSolution(report.navigation.fixType, report.integrity);
    if (session && session == _session) {
        const GPSObservation observation = session->observation(report, _scheduler->nowUs());
        _positionHealth->updateObservation(observation);
        _addToSolutionHistory(report.navigation, observation);
    }
    if (session && session == _session) {
        _siteAveraging->addReport(report.navigation, report.navigation.timestampUs ? report.navigation.timestampUs : _scheduler->nowUs());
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
    const auto source = _correctionManager ? _correctionManager->configuredSource() : GPSCorrectionSettings::HighestPriority;
    if (source != GPSCorrectionSettings::HighestPriority && source != GPSCorrectionSettings::LocalReceiver) {
        //: %1 is the selected correction source, such as NTRIP. The other names are a setting, its options and a settings page.
        warnings << tr("Vehicles do not get this base's corrections because Vehicle correction source is set to %1. "
                       "In RTK Corrections, select Highest priority or Local base station.")
                        .arg(GPSCorrectionManager::sourceName(source));
    }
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
         .fixType = gpsFixQualityFromValue(_facts->fixType()->rawValue().toInt()),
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
