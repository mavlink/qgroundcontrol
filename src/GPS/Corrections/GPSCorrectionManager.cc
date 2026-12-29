#include "GPSCorrectionManager.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <QtCore/QtMath>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QNetworkInterface>

#include "AppMessages.h"
#include "AudioOutput.h"
#include "GPSEllipsoidCoordinate.h"
#include "LinkConfiguration.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategory.h"
#include "RTCMFramer.h"
#include "RuntimeScheduler.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

QGC_LOGGING_CATEGORY(GPSCorrectionManagerLog, "GPS.Corrections.GPSCorrectionManager")

namespace {

/// Whether this host's own sockets may receive datagrams sent to @a target. The UDP input is dual-stack, so an
/// IPv4-mapped IPv6 target reaches it as the IPv4 address does, and multicast loops back to local group members.
bool reachesThisHost(const QHostAddress& target)
{
    const auto matches = [&target](const QHostAddress& address) { return !address.isNull() && address.isEqual(target, QHostAddress::TolerantConversion); };
    if (target.isLoopback() || target.isBroadcast() || target.isMulticast() || matches(QHostAddress::Any)) {
        return true;
    }
    return std::ranges::any_of(QNetworkInterface::allInterfaces(), [&matches](const QNetworkInterface& interface) {
        return std::ranges::any_of(interface.addressEntries(), [&matches](const QNetworkAddressEntry& entry) { return matches(entry.ip()) || matches(entry.broadcast()); });
    });
}

void speakCorrectionAlert(const QString& text)
{
    if (auto* audio = AudioOutput::instance()) {
        audio->say(text);
    }
}

}  // namespace

GPSCorrectionSourceHandle::GPSCorrectionSourceHandle(GPSCorrectionManager* manager, GPSCorrectionSettings::CorrectionSource source, const QString& instance)
    : _manager(manager)
    , _source(source)
    , _instance(instance)
{
    manager->_beginSource(source);
}

GPSCorrectionSourceHandle::~GPSCorrectionSourceHandle()
{
    if (_manager) {
        _manager->_endSource(_source, _interrupted);
    }
}

void GPSCorrectionSourceHandle::submit(const QByteArray& data, qint64 receivedAtMs, const QString& instance) const
{
    if (_manager) {
        _manager->_submit(_source, instance.isEmpty() ? _instance : instance, data, receivedAtMs);
    }
}

GPSCorrectionManager::GPSCorrectionManager(QObject* parent, RuntimeScheduler* scheduler, const Alerts& alerts)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _refreshTask(_scheduler, this)
    , _tickTask(_scheduler, this)
    , _selectedRate([scheduler = _scheduler]() { return scheduler->nowUs(); })
    , _lineRate([scheduler = _scheduler]() { return scheduler->nowUs(); }, LINE_RATE_WINDOW)
    , _udpInput(this, _scheduler)
    , _caster(this, _scheduler)
    , _alerts{.showAlert = alerts.showAlert ? alerts.showAlert : QGC::showCriticalVehicleMessage, .speak = alerts.speak ? alerts.speak : speakCorrectionAlert}
{
    qCDebug(GPSCorrectionManagerLog) << this;
    connect(&_udpInput, &RTCMUdpInput::frameReceived, this, [this](const QString& sender, const QByteArray& data, qint64 receivedAtMs) {
        if (_udpSource) {
            _udpSource->submit(data, receivedAtMs, sender);
        }
    });
    connect(&_caster, &RTCMCaster::clientCountChanged, this, &GPSCorrectionManager::casterChanged);
    if (auto* const vehicles = MultiVehicleManager::instance()) {
        connect(vehicles, &MultiVehicleManager::activeVehicleChanged, this, &GPSCorrectionManager::_followActiveVehicle);
        _followActiveVehicle(vehicles->activeVehicle());
    }
    _tickTask.scheduleRepeating(std::chrono::seconds(1), [this]() {
        _retryUdpInput();
        if (!_casterError.isEmpty()) {
            _startCaster(_configuration->caster);
        }
        _selectedRate.refresh();
        _lineRate.refresh();
        _refresh(true);
    });
    _refresh();
}

std::unique_ptr<GPSCorrectionSourceHandle> GPSCorrectionManager::openSource(GPSCorrectionSettings::CorrectionSource source, const QString& instance)
{
    return std::unique_ptr<GPSCorrectionSourceHandle>(new GPSCorrectionSourceHandle(this, source, instance));
}

GPSCorrectionManager::~GPSCorrectionManager()
{
    qCDebug(GPSCorrectionManagerLog) << this;
    blockSignals(true);
    shutdown();
}

void GPSCorrectionManager::setConfiguration(const Configuration& configuration)
{
    if (_shutdown || configuration == _configuration) {
        return;
    }
    const std::optional<Configuration> previous = std::exchange(_configuration, configuration);
    _selector.configure(configuration.source, _scheduler->nowMs());
    _rtcmMavlink.setVehicles(configuration.vehicles);
    const bool inputChanged = !previous || previous->udpInput != configuration.udpInput;
    const bool enabledChanged = (previous && previous->udpInput.enabled) != configuration.udpInput.enabled;
    const bool inputNotified = inputChanged && (_applyUdpInput() || enabledChanged);
    // The output also depends on the input port, which it must not feed back into.
    const bool outputNotified = (inputChanged || previous->udpOutput != configuration.udpOutput) && _applyUdpOutput();
    if (!previous || previous->caster != configuration.caster) {
        _applyCaster(configuration.caster);
    }
    _refresh();
    if (inputNotified) {
        emit udpInputChanged();
    }
    if (outputNotified) {
        emit udpOutputChanged();
    }
}

bool GPSCorrectionManager::_applyUdpOutput()
{
    const UdpOutputConfiguration& output = _configuration->udpOutput;
    const QString address = output.address.trimmed();
    _udpOutput.stop();
    QString error;
    if (output.enabled) {
        // Forwarding to this host's own UDP input would feed the selected stream back into itself.
        if (_udpInputEnabled() && output.port == _configuration->udpInput.port && reachesThisHost(QHostAddress(address))) {
            qCWarning(GPSCorrectionManagerLog) << "Not forwarding corrections to this host's own UDP input port" << output.port;
            //: %1 is an IP address, %2 a UDP port
            error = tr("Not forwarding to %1 port %2: this computer's UDP input receives on that port.").arg(address, QString::number(output.port));
        } else if (!_udpOutput.configure(address, output.port)) {
            error = tr("Enter an IP address and a port for UDP output.");
        }
    }
    return std::exchange(_udpOutputError, error) != error;
}

void GPSCorrectionManager::_applyCaster(const CasterConfiguration& caster)
{
    const bool wasListening = _caster.isListening();
    const bool hadError = !_casterError.isEmpty();
    _caster.stop();
    _casterError.clear();
    if (caster.enabled) {
        _startCaster(caster);
    } else if (wasListening || hadError) {
        emit casterChanged();
    }
}

void GPSCorrectionManager::_startCaster(const CasterConfiguration& caster)
{
    QString error;
    if (caster.password.isEmpty()) {
        error = tr("Set a password for the NTRIP caster.");
    } else if (QString reason; !_caster.start(caster.port, caster.password, &reason)) {
        //: %1 is a TCP port, %2 the system's reason
        error = tr("The NTRIP caster cannot listen on TCP port %1: %2").arg(caster.port).arg(reason);
    }
    // The tick retries every second, so only a new reason is worth a warning.
    if (std::exchange(_casterError, error) == error && !error.isEmpty()) {
        return;
    }
    if (!error.isEmpty() && !caster.password.isEmpty()) {
        qCWarning(GPSCorrectionManagerLog) << "NTRIP caster unavailable:" << error;
    }
    emit casterChanged();
}

bool GPSCorrectionManager::_applyUdpInput()
{
    const QString previousError = _udpInputError;
    _udpSource.reset();
    _udpInput.stop();
    _udpInputError.clear();
    if (_udpInputEnabled()) {
        _startUdpInput();
    }
    return _udpInputError != previousError;
}

void GPSCorrectionManager::_startUdpInput()
{
    const quint16 port = _configuration->udpInput.port;
    QString error;
    if (!_udpInput.start(port, &error)) {
        const QString reason = tr("Cannot listen on UDP port %1: %2").arg(port).arg(error);
        // The tick retries every second, so only a new reason is worth a warning.
        if (std::exchange(_udpInputError, reason) != reason) {
            qCWarning(GPSCorrectionManagerLog) << "UDP correction input unavailable:" << reason;
        }
        return;
    }
    _udpInputError.clear();
    _udpSource = openSource(GPSCorrectionSettings::Udp, QString());
}

void GPSCorrectionManager::_retryUdpInput()
{
    if (!_udpInputEnabled() || _udpInputError.isEmpty()) {
        return;
    }
    const QString previousError = _udpInputError;
    _startUdpInput();
    if (_udpInputError != previousError) {
        emit udpInputChanged();
    }
}

bool GPSCorrectionManager::_udpInputEnabled() const
{
    return _configuration && _configuration->udpInput.enabled;
}

void GPSCorrectionManager::_beginSource(GPSCorrectionSettings::CorrectionSource source)
{
    _selector.beginSource(source, _scheduler->nowMs());
    _scheduleRefresh();
}

void GPSCorrectionManager::_endSource(GPSCorrectionSettings::CorrectionSource source, bool interrupted)
{
    _selector.endSource(source, _scheduler->nowMs());
    if (!interrupted && source == _alertSource) {
        _lossAlert = {};
    }
    _scheduleRefresh();
}

void GPSCorrectionManager::_submit(GPSCorrectionSettings::CorrectionSource source, const QString& instance, const QByteArray& data, qint64 receivedAtMs)
{
    const qint64 now = _scheduler->nowMs();
    // A stream can expire and resume at the same endpoint between two refreshes.
    if (!_selector.selectedStream(now)) {
        _trackStream({});
    }
    if (_selector.submit(source, instance, receivedAtMs, now)) {
        const QDeadlineTimer deadline(GPSCorrectionSelector::FRESHNESS_TIMEOUT - std::chrono::milliseconds(now - receivedAtMs), Qt::PreciseTimer);
        _trackStream({.source = static_cast<int>(source), .instanceId = instance});
        _messageHistory[RTCMFramer::frameMessageId(data)].record(receivedAtMs);
        _streamContent.record(data, receivedAtMs);
        _selectedRate.recordBytes(data.size());
        const auto submitted = _rtcmMavlink.submitToOutputs(data, std::chrono::milliseconds(now));
        // Close a finished window first, so that it does not count the epoch that starts the next one.
        _lineRate.refresh();
        _lineRate.recordBytes(static_cast<qsizetype>(submitted.lineBytes));
        _alertSource = source;
        _lossAlert.record(submitted.vehicles);
        if (submitted.complete || submitted.incomplete) {
            _completeFrames += submitted.complete;
            _incompleteFrames += submitted.incomplete;
            emit vehicleFramesChanged();
        }
        if (submitted.bytes) {
            emit vehicleBytesSubmittedChanged();
        }
        _forwardToUdpOutput(data);
        _caster.send(data);
        emit correctionRouted(source, data, deadline);
    }
    _scheduleRefresh();
}

void GPSCorrectionManager::_trackStream(const GPSCorrectionStream& stream)
{
    if (_trackedStream == stream) {
        return;
    }
    _trackedStream = stream;
    _selectedRate.resetRate();
    _lineRate.resetRate();
    _messageHistory.clear();
    _streamContent.clear();
}

void GPSCorrectionManager::MessageHistory::record(qint64 receivedAtMs)
{
    ++count;
    if (!batches.isEmpty() && receivedAtMs <= batches.last().receivedAtMs) {
        if (receivedAtMs == batches.last().receivedAtMs) {
            ++batches.last().frames;
        }
        return;
    }
    if (overdue(receivedAtMs)) {
        batches.clear();
    } else if (batches.size() == WINDOW) {
        batches.erase(batches.begin());
    }
    batches.append({receivedAtMs});
}

bool GPSCorrectionManager::MessageHistory::overdue(qint64 nowMs) const
{
    if (batches.size() < 2) {
        return false;
    }
    // A buffered stream can be silent between reads even when its frame rate is high.
    const double elapsedMs = static_cast<double>(batches.last().receivedAtMs - batches.first().receivedAtMs);
    const double batchIntervalMs = elapsedMs / static_cast<double>(batches.size() - 1);
    constexpr int MISSED_INTERVALS = 3;
    constexpr int JITTER_MARGIN_MS = 1000;
    return static_cast<double>(nowMs - batches.last().receivedAtMs) > MISSED_INTERVALS * batchIntervalMs + JITTER_MARGIN_MS;
}

double GPSCorrectionManager::MessageHistory::intervalSeconds(qint64 nowMs) const
{
    if (batches.size() < 2 || overdue(nowMs)) {
        return 0;
    }
    // Only frames after the oldest batch span a measurable interval.
    quint64 frames = 0;
    for (qsizetype i = 1; i < batches.size(); ++i) {
        frames += batches[i].frames;
    }
    return static_cast<double>(batches.last().receivedAtMs - batches.first().receivedAtMs) / static_cast<double>(frames) / 1000.0;
}

void GPSCorrectionManager::_forwardToUdpOutput(const QByteArray& data)
{
    if (!_udpOutput.isEnabled() || data.isEmpty()) {
        return;
    }
    QString error;
    if (_udpOutput.forward(data) == 0) {
        //: %1 is an IP address, %2 a UDP port, %3 the system error.
        error = tr("Not forwarding to %1 port %2: %3").arg(_udpOutput.address(), QString::number(_udpOutput.port()), _udpOutput.errorString());
    }
    if (std::exchange(_udpOutputError, error) != error) {
        emit udpOutputChanged();
    }
}

QString GPSCorrectionManager::sourceName(int source)
{
    switch (static_cast<GPSCorrectionSettings::CorrectionSource>(source)) {
    case GPSCorrectionSettings::LocalReceiver:
        return tr("Local base station");
    case GPSCorrectionSettings::Ntrip:
        return tr("NTRIP");
    case GPSCorrectionSettings::Udp:
        return tr("UDP");
    case GPSCorrectionSettings::HighestPriority:
        break;
    }
    return tr("Unclassified");
}

void GPSCorrectionManager::_refresh(bool tick)
{
    const qint64 now = _scheduler->nowMs();
    const auto selected = _selector.selectedStream(now);
    const GPSCorrectionStream stream = selected.value_or(GPSCorrectionStream{});
    _trackStream(stream);
    State state = State::Inactive;
    if (selected) {
        state = State::Fresh;
    } else if (!_shutdown && (_selector.hasSources() || _udpInputEnabled())) {
        state = State::Waiting;
    }
    // Every value is recorded before the first signal, so that observers never see a mix of old and new.
    QVarLengthArray<void (GPSCorrectionManager::*)(), 8> changed;
    const auto record = [&changed](auto& shown, auto value, void (GPSCorrectionManager::*signal)()) {
        if (shown != value) {
            shown = std::move(value);
            changed.append(signal);
        }
    };
    record(_referenceRevision, _streamContent.referenceRevision(), &GPSCorrectionManager::referenceChanged);
    const bool streamChanged = std::exchange(_selected, stream) != stream;
    if (std::exchange(_state, state) != state || streamChanged) {
        changed.append(&GPSCorrectionManager::stateChanged);
    }
    record(_selectedBytesPerSecond, static_cast<quint64>(qRound64(_selectedRate.bytesPerSec())), &GPSCorrectionManager::selectedBytesPerSecondChanged);
    QList<RTCMMessageCount> counts;
    counts.reserve(_messageHistory.size());
    for (auto [id, history] : std::as_const(_messageHistory).asKeyValueRange()) {
        counts.append({id, history.count, history.intervalSeconds(now)});
    }
    record(_messageCounts, std::move(counts), &GPSCorrectionManager::messageCountsChanged);
    const bool monitor = tick && _lossAlert.armed();
    const auto outputs = state == State::Fresh || monitor ? _rtcmMavlink.outputs() : QList<RTCMMAVLink::Output>{};
    record(_noVehicleOutput, state == State::Fresh && outputs.isEmpty(), &GPSCorrectionManager::noVehicleOutputChanged);
    record(_linkCapacityWarning, state == State::Fresh ? _describeLinkCapacity(outputs, now) : QString(), &GPSCorrectionManager::linkCapacityWarningChanged);
    record(_activeLinkShared, !_shutdown && _rtcmMavlink.activeLinkShared(), &GPSCorrectionManager::activeLinkSharedChanged);
    RTCMStationStatus status{.id = _streamContent.stationId(), .previousId = _streamContent.previousStationId()};
    QGeoCoordinate base;
    if (const auto& station = _streamContent.station()) {
        const std::chrono::milliseconds age{std::max<qint64>(0, now - _streamContent.positionAtMs())};
        status.positionAgeSeconds = std::chrono::duration_cast<std::chrono::seconds>(age).count();
        if (age < RTCMStreamContent::POSITION_TIMEOUT) {
            base = gpsEllipsoidCoordinate(station->position);
            status.antennaHeightMeters = _streamContent.antennaHeightMeters(now).value_or(-1);
            status.positionChangeMeters = _streamContent.positionChangeMeters(now).value_or(-1);
            status.nonPhysical = station->nonPhysical;
        }
    }
    record(_stationStatus, status, &GPSCorrectionManager::stationStatusChanged);
    record(_basePosition, base, &GPSCorrectionManager::basePositionChanged);
    for (const auto signal : changed) {
        emit(this->*signal)();
    }
    _refreshStreamContent(now);
    if (monitor && !_shutdown) {
        _alertOnLoss(outputs, now);
    }
}

void GPSCorrectionManager::_followActiveVehicle(Vehicle* vehicle)
{
    disconnect(_primaryLinkConnection);
    const auto* const links = vehicle ? vehicle->vehicleLinkManager() : nullptr;
    if (links) {
        _primaryLinkConnection = connect(links, &VehicleLinkManager::primaryLinkChanged, this, [this, links]() { _followActiveLink(links->primaryLinkConfiguration()); });
    }
    _followActiveLink(links ? links->primaryLinkConfiguration() : nullptr);
}

void GPSCorrectionManager::_followActiveLink(const LinkConfiguration* config)
{
    disconnect(_linkLatencyConnection);
    if (config) {
        _linkLatencyConnection = connect(config, &LinkConfiguration::highLatencyChanged, this, [this, config]() { _updateActiveLink(config); });
    }
    _updateActiveLink(config);
}

void GPSCorrectionManager::_updateActiveLink(const LinkConfiguration* config)
{
    const bool eligible = RTCMMAVLink::acceptsCorrections(config);
    const bool highLatency = config && config->isHighLatency();
    const bool eligibleChanged = std::exchange(_activeLinkEligible, eligible) != eligible;
    if (std::exchange(_activeLinkHighLatency, highLatency) != highLatency || eligibleChanged) {
        emit activeLinkChanged();
    }
}

QString GPSCorrectionManager::_describeLinkCapacity(const QList<RTCMMAVLink::Output>& outputs, qint64 now) const
{
    const RTCMMAVLink::Output* slowest = nullptr;
    for (const auto& output : outputs) {
        if (output.load.baud > 0 && (!slowest || output.load.baud < slowest->load.baud)) {
            slowest = &output;
        }
    }
    const double neededBaud = _lineRate.bytesPerSec() * RTCMLinkLimiter::LINE_BITS_PER_BYTE;
    const double usableBaud = slowest ? slowest->load.baud * RTCMLinkLimiter::CAPACITY_PERCENT / 100.0 : 0;
    if (!slowest || neededBaud <= usableBaud) {
        const auto congested = std::ranges::find_if(outputs, [this, now](const auto& output) { return _rtcmMavlink.congested(output, std::chrono::milliseconds(now)); });
        if (congested == outputs.end()) {
            return {};
        }
        //: %1 is the name of a communication link.
        return tr("Link %1 cannot keep up with the data sent to it. Some corrections are left out to keep vehicle commands on time. Use a faster link or a correction stream "
                  "with less data.")
            .arg(congested->linkName);
    }
    const int percent = qCeil(100.0 * neededBaud / usableBaud);
    //: %1 is a percentage above 100, %2 the name of a communication link, %3 its baud rate.
    return tr("Corrections need %1% of the capacity they have on link %2 at %3 baud. Some are left out to keep vehicle commands on time. Use a faster link or a correction "
              "stream with less data.")
        .arg(QString::number(percent), slowest->linkName, QString::number(slowest->load.baud));
}

void GPSCorrectionManager::_refreshStreamContent(qint64 now)
{
    QStringList constellations;
    for (const RTCMStreamContent::Observed& observed : _streamContent.observed(now)) {
        const QString name = gpsConstellationName(observed.constellation);
        //: %1 is a satellite constellation, such as Galileo, and %2 the number of its satellites the corrections have
        //: observations of. The space between them is a no-break space.
        constellations.append(tr("%1\u00A0%2").arg(name).arg(observed.satellites));
    }
    const QString content = constellations.join(QStringLiteral(", "));
    QString warning;
    switch (_streamContent.problem(now)) {
    case RTCMStreamContent::Problem::NoObservations:
        warning = tr("The selected stream has carried no satellite observations in the last 30 seconds.");
        break;
    case RTCMStreamContent::Problem::NoStationPosition:
        warning = tr("No valid base position (RTCM 1005 or 1006) matches the station sending observations.");
        break;
    case RTCMStreamContent::Problem::None:
        if (_streamContent.glonassWithoutBiases(now)) {
            warning = tr("GLONASS observations arrived without matching code-phase biases (RTCM 1230). Some receivers may not use them for an RTK fix.");
        }
        break;
    }
    const bool contentChanged = std::exchange(_streamContentText, content) != content;
    if (std::exchange(_streamWarning, warning) != warning || contentChanged) {
        emit streamContentChanged();
    }
}

void GPSCorrectionManager::_alertOnLoss(const QList<RTCMMAVLink::Output>& outputs, qint64 now)
{
    QSet<int> selected;
    for (const auto& output : outputs) {
        for (const auto& vehicle : output.vehicles) {
            selected.insert(vehicle.id);
        }
    }
    using Stream = GPSCorrectionLossAlert::Stream;
    const auto stream = _state == State::Fresh ? Stream::Fresh : Stream::Stale;
    switch (_lossAlert.update(stream, selected, now)) {
    case GPSCorrectionLossAlert::Event::Lost: {
        QStringList ids;
        for (const int id : _lossAlert.newlyLostVehicles()) {
            ids.append(QString::number(id));
        }
        //: %1 is a vehicle ID or a comma-separated list of IDs.
        const QString text =
            (ids.size() == 1 ? tr("RTK correction stream stopped for vehicle %1.") : tr("RTK correction stream stopped for vehicles %1.")).arg(ids.join(QStringLiteral(", ")));
        _alerts.showAlert(text);
        _alerts.speak(text);
        break;
    }
    case GPSCorrectionLossAlert::Event::Resumed:
        _alerts.speak(tr("RTK correction stream resumed."));
        break;
    case GPSCorrectionLossAlert::Event::None:
        break;
    }
}

void GPSCorrectionManager::_scheduleRefresh()
{
    if (!_shutdown && !_refreshTask.active()) {
        _refreshTask.schedule(std::chrono::milliseconds(100), [this]() { _refresh(); });
    }
}

void GPSCorrectionManager::shutdown()
{
    if (_shutdown) {
        return;
    }
    _shutdown = true;
    _tickTask.cancel();
    _refreshTask.cancel();
    _rtcmMavlink.setOutputProvider({});
    _udpOutput.stop();
    _caster.stop();
    _udpSource.reset();
    _selector.shutdown();
    _udpInput.stop();
    _refresh();
}
