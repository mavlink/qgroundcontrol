#include "NTRIPManager.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtNetwork/QHostAddress>

#include "GPSCorrectionManager.h"
#include "NTRIPError.h"
#include "NTRIPHttpSession.h"
#include "NTRIPHttpTransport.h"
#include "QGCLoggingCategory.h"
#include "QGCNetworkAvailabilityMonitor.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(NTRIPManagerLog, "GPS.NTRIPManager")

namespace {

bool isRetryable(NTRIPError error, bool streamServed)
{
    switch (error) {
    case NTRIPError::InvalidStream:
    case NTRIPError::InvalidMountpoint:
        // A previously working mountpoint may only be offline. Repeated requests for a typo can get a client banned.
        return streamServed;
    case NTRIPError::AuthFailed:
    case NTRIPError::InvalidConfig:
    case NTRIPError::RequestRejected:
    // TLS failures recur the same way until the user changes the TLS settings.
    case NTRIPError::SslError:
        return false;
    default:
        return true;
    }
}

bool sameStream(const NTRIPConnectionConfig& a, const NTRIPConnectionConfig& b)
{
    return a.url() == b.url() && a.username == b.username && a.password == b.password && a.allowSelfSignedCerts == b.allowSelfSignedCerts;
}

bool sameBackup(const NTRIPConnectionConfig& a, const NTRIPConnectionConfig& b)
{
    if (!sameStream(a, b)) {
        return false;
    }
    // A replacement certificate can resolve a TLS refusal. Equivalent host spellings can change the pin prefix.
    return !a.useTls || !a.allowSelfSignedCerts ||
        (a.validCertificatePin(a.pinnedCertificate) && b.validCertificatePin(b.pinnedCertificate) && a.pinnedCertificate.right(64) == b.pinnedCertificate.right(64));
}

QString correctionSourceInstance(const NTRIPConnectionConfig& connection)
{
    QUrl endpoint = connection.url();
    endpoint.setScheme(connection.useTls ? QStringLiteral("ntrips") : QStringLiteral("ntrip"));
    return endpoint.toString(QUrl::FullyEncoded);
}

}  // namespace

std::optional<QSet<int>> NTRIPRTCMFilterConfig::messageIds() const
{
    QSet<int> ids;
    if (whitelist.trimmed().isEmpty()) {
        return ids;
    }
    for (const auto& token : whitelist.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString entry = token.trimmed();
        if (entry.isEmpty()) {
            continue;
        }
        bool ok = false;
        const int id = entry.toInt(&ok);
        if (!ok || id < 1 || id > 4095) {
            return std::nullopt;
        }
        ids.insert(id);
    }
    return ids.isEmpty() ? std::nullopt : std::optional{ids};
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------

NTRIPManager::NTRIPManager(QObject* parent, RuntimeScheduler* scheduler, const Dependencies& dependencies)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _settingsDebounceTask(_scheduler, this)
    , _vehicleHoldTask(_scheduler, this)
    , _reconnectTask(_scheduler, this)
    , _countdownTask(_scheduler, this)
    , _retryExpiryTask(_scheduler, this)
    , _ggaReporter(this, _scheduler)
    // The display agrees with routing, which stops using a stream after the same age.
    , _stats(GPSCorrectionSelector::FRESHNESS_TIMEOUT, this, _scheduler)
    , _correctionManager(dependencies.corrections)
    , _networkMonitor(dependencies.network)
    , _casterVersions(std::make_shared<NTRIPCasterVersions>())
    , _sourceTableController(this, _scheduler, _casterVersions)
{
    qCDebug(NTRIPManagerLog) << this;

    connect(&_stats, &NTRIPConnectionStats::statsChanged, this, &NTRIPManager::_refreshMessageFilterError);
    connect(&_ggaReporter, &NTRIPGgaReporter::sourceChanged, this, [this](const QString& source) {
        if (_connectionStatus == ConnectionStatus::Connected && !source.isEmpty() && _stats.messagesReceived() == 0) {
            _statusMessage = tr("Connected, waiting for corrections");
            _publish();
        }
        emit ggaSourceChanged();
    });

    connect(&_sourceTableController, &NTRIPSourceTableController::certificatePinned, this, &NTRIPManager::_setPinnedCertificate);

    connect(_casterVersions.get(), &NTRIPCasterVersions::changed, this, [this]() {
        const QString saved = _casterVersions->saved();
        if (std::exchange(_configuration.version1Casters, saved) != saved) {
            emit version1CastersChanged(saved);
        }
    });

    if (_networkMonitor) {
        connect(_networkMonitor, &QGCNetworkAvailabilityMonitor::availableChanged, this, [this](bool available) {
            if (!available || _shutdown || _connectionStatus != ConnectionStatus::Reconnecting || !_waitingForNetwork) {
                return;
            }
            _resumeReconnect();
            _publish();
        });
    }
}

NTRIPManager::~NTRIPManager()
{
    qCDebug(NTRIPManagerLog) << this;
    // Observers must not see the teardown of an object that is being destroyed.
    blockSignals(true);
    shutdown();
}

QString NTRIPManager::statusMessage() const
{
    QString message = _statusMessage;
    if (_reconnectTask.active()) {
        const auto remaining = std::chrono::milliseconds(_reconnectAtMs - _scheduler->nowMs());
        const auto seconds = std::chrono::ceil<std::chrono::seconds>(remaining).count();
        message = tr("Reconnecting in %1s: %2").arg((std::max<qint64>) (1, seconds)).arg(message);
    }
    return _savedCaster ? tr("%1 (saved caster %2)").arg(message, _savedCaster->name) : message;
}

QString NTRIPManager::securityWarning() const
{
    return _connectionStatus == ConnectionStatus::Connected ? _runningConnection.credentialsInClearWarning() : QString();
}

QString NTRIPManager::connectionStatusText() const
{
    switch (_connectionStatus) {
    case ConnectionStatus::Disconnected:
        return tr("Disconnected");
    case ConnectionStatus::Connecting:
        return tr("Connecting");
    case ConnectionStatus::Connected:
        return tr("Connected");
    case ConnectionStatus::Reconnecting:
        return tr("Reconnecting");
    case ConnectionStatus::Error:
        break;
    }
    return tr("Error");
}

void NTRIPManager::init()
{
    if (_initialized || _shutdown) {
        qCWarning(NTRIPManagerLog) << "Already initialized or shut down";
        return;
    }
    _initialized = true;
    _ggaReporter.configure(_configuration.gga);
    _applyConfiguration();
}

void NTRIPManager::setConfiguration(const Configuration& configuration)
{
    if (_shutdown || configuration == _configuration) {
        return;
    }
    const bool ggaChanged = configuration.gga != _configuration.gga;
    const bool failoverChanged = configuration.failover != _configuration.failover || configuration.savedCasters != _configuration.savedCasters;
    const bool streamChanged = configuration.enabled != _configuration.enabled || configuration.connection != _configuration.connection;
    const bool policyChanged = configuration.dataCapMB != _configuration.dataCapMB || configuration.requireVehicle != _configuration.requireVehicle;
    const bool filterChanged = configuration.filter != _configuration.filter;
    const bool versionsChanged = configuration.version1Casters != _configuration.version1Casters;
    _configuration = configuration;
    if (versionsChanged) {
        _casterVersions->restore(configuration.version1Casters);
    }
    if (filterChanged) {
        _messageIds = configuration.filter.messageIds();
    }
    // Opting out forgets the pinned certificate, so opting in again trusts the caster's current certificate.
    QString& pin = _configuration.connection.pinnedCertificate;
    const bool pinForgotten = !_configuration.connection.allowSelfSignedCerts && !pin.isEmpty();
    if (pinForgotten) {
        pin.clear();
    }
    if (streamChanged) {
        _sourceTableController.clearIfCasterChanged(_configuration.connection);
        if (_isEnabled()) {
            _sourceTableController.cancel();
        }
    }
    if (_initialized && ggaChanged) {
        _ggaReporter.configure(configuration.gga);
    }
    if (failoverChanged) {
        _castersLeftOut.removeIf([&configuration](const NTRIPConnectionConfig& rejected) {
            return std::ranges::none_of(configuration.savedCasters, [&rejected](const SavedCaster& caster) { return sameBackup(rejected, caster.connection); });
        });
    }
    // A profile keeps its identity when another profile changes or the user reorders the list.
    const bool backupRemoved = _savedCaster && (!configuration.failover || !configuration.savedCasters.contains(*_savedCaster));
    const bool reconfigure = streamChanged || backupRemoved;
    _reconfigureStream |= reconfigure;
    if (!_isEnabled() && _connectionStatus == ConnectionStatus::Connecting) {
        // Retire a cancelled handshake before it can announce a connection and start reporting GGA.
        _stop();
    } else if (backupRemoved && _transport) {
        // Retire the backup before its handshake or queued corrections can reach the new configuration.
        _settingsDebounceTask.cancel();
        _applyConfiguration();
    } else if (_initialized && (reconfigure || policyChanged)) {
        if (_connectionStatus == ConnectionStatus::Reconnecting && (reconfigure || _dataCapReached())) {
            // Do not retry a removed profile or a disabled connection during the debounce interval.
            _cancelReconnect();
            _reconfigureStream = true;
        }
        _settingsDebounceTask.schedule(SETTINGS_DEBOUNCE, [this]() { _applyConfiguration(); });
    }
    if (streamChanged || failoverChanged) {
        _refreshFailoverIssues();
    }
    if (pinForgotten) {
        emit certificatePinChanged(QString());
    }
    if (filterChanged) {
        _refreshMessageFilterError();
    }
}

void NTRIPManager::setGgaPositionProvider(NTRIPGgaReporter::PositionSource source, NTRIPGgaReporter::PositionProvider provider)
{
    if (_initialized || _transport) {
        qCWarning(NTRIPManagerLog) << "Inject GGA position providers before initializing NTRIP";
        return;
    }
    _ggaReporter.setPositionProvider(source, std::move(provider));
}

// -----------------------------------------------------------------------------
// Public control surface
// -----------------------------------------------------------------------------

void NTRIPManager::retryNTRIP()
{
    if (_shutdown || _connectionStatus != ConnectionStatus::Error) {
        return;
    }
    _linkBytes = 0;
    _stoppedAtCap = false;
    _configuration.enabled = true;
    _sourceTableController.cancel();
    _start();
    emit enableRequested();
}

void NTRIPManager::shutdown()
{
    if (_shutdown) {
        return;
    }
    _shutdown = true;
    _sourceTableController.cancel();
    _stop();
}

void NTRIPManager::fetchMountpoints(const QGeoCoordinate& sortCoordinate)
{
    if (_shutdown) {
        return;
    }
    _sourceTableController.fetch(_configuration.connection, sortCoordinate);
}

// -----------------------------------------------------------------------------
// State machine
// -----------------------------------------------------------------------------

void NTRIPManager::_start()
{
    if (_shutdown || _connectionStatus == ConnectionStatus::Connecting || _connectionStatus == ConnectionStatus::Connected) {
        return;
    }
    _settingsDebounceTask.cancel();
    _reconfigureStream = false;
    _castersLeftOut.clear();
    _useEnteredCaster();
    _cancelReconnect();
    _reconnectBackoff.reset();
    _dispatch(_shouldWaitForVehicle() ? Event::NoVehicle : Event::StartRequested);
    _publish();
}

void NTRIPManager::_stop()
{
    _settingsDebounceTask.cancel();
    _reconfigureStream = false;
    _castersLeftOut.clear();
    _useEnteredCaster();
    _cancelReconnect();
    _dispatch(Event::StopRequested);
    _publish();
}

void NTRIPManager::_publish()
{
    // Each value is recorded before its signal, so an observer that re-enters the manager cannot cause a repeat.
    if (std::exchange(_notified.status, _connectionStatus) != _connectionStatus) {
        emit connectionStatusChanged();
    }
    _refreshFailoverIssues();
    _publishUsage();
    if (const QString mountpoint = streamMountpoint(); std::exchange(_notified.streamMountpoint, mountpoint) != mountpoint) {
        emit streamMountpointChanged();
    }
    if (const QString backup = activeBackup(); std::exchange(_notified.activeBackup, backup) != backup) {
        emit activeBackupChanged();
    }
    _publishStatusMessage();
    if (const QString warning = securityWarning(); std::exchange(_notified.securityWarning, warning) != warning) {
        emit securityWarningChanged();
    }
}

void NTRIPManager::_publishStatusMessage()
{
    if (const QString message = statusMessage(); std::exchange(_notified.message, message) != message) {
        emit statusMessageChanged();
    }
}

bool NTRIPManager::_dispatch(Event ev, const QString& detail, std::chrono::milliseconds retryAfter)
{
    using CS = ConnectionStatus;

    struct Transition
    {
        CS from;
        Event event;
        CS to;
    };

    // Every legal transition; events not listed for the current state are ignored. Entry actions are in
    // _onEnterState().
    static constexpr Transition kTransitions[] = {
        // Disconnected: user or settings can kick us into Connecting.
        {CS::Disconnected, Event::StartRequested, CS::Connecting},

        // Connecting: transport handshake outcome.
        {CS::Connecting, Event::TransportConnected, CS::Connected},
        {CS::Connecting, Event::TransportError, CS::Reconnecting},
        {CS::Connecting, Event::TransportFatalError, CS::Error},
        {CS::Connecting, Event::ConfigInvalid, CS::Error},
        {CS::Connecting, Event::StopRequested, CS::Disconnected},

        // Connected: streaming; may lose link or be stopped.
        {CS::Connected, Event::TransportError, CS::Reconnecting},
        {CS::Connected, Event::TransportFatalError, CS::Error},
        {CS::Connected, Event::StopRequested, CS::Disconnected},
        {CS::Connected, Event::HotReconfigure, CS::Connecting},

        // Self-transition: a transport-affecting setting changed mid-handshake. Re-runs the Connecting entry action
        // (teardown + restart) without a state change so the in-flight attempt picks up the new config.
        {CS::Connecting, Event::HotReconfigure, CS::Connecting},

        // Reconnecting: backoff timer owns when we try again, but user/settings can short-circuit it.
        {CS::Reconnecting, Event::ReconnectDue, CS::Connecting},
        {CS::Reconnecting, Event::ReconnectGaveUp, CS::Error},
        {CS::Reconnecting, Event::StopRequested, CS::Disconnected},
        {CS::Reconnecting, Event::StartRequested, CS::Connecting},

        {CS::Disconnected, Event::NoVehicle, CS::Reconnecting},
        {CS::Error, Event::NoVehicle, CS::Reconnecting},
        {CS::Connecting, Event::NoVehicle, CS::Reconnecting},
        {CS::Connected, Event::NoVehicle, CS::Reconnecting},
        {CS::Reconnecting, Event::NoVehicle, CS::Reconnecting},

        {CS::Connecting, Event::DataCapReached, CS::Error},
        {CS::Connected, Event::DataCapReached, CS::Error},
        {CS::Reconnecting, Event::DataCapReached, CS::Error},

        // Error: user-visible fault. User retry or stop both resolve it.
        {CS::Error, Event::StartRequested, CS::Connecting},
        {CS::Error, Event::StopRequested, CS::Disconnected},
    };

    for (const auto& row : kTransitions) {
        if (row.from == _connectionStatus && row.event == ev) {
            // Automatic failover continues the same outage even when it changes the endpoint.
            if (ev == Event::ReconnectDue && _correctionSource) {
                _correctionSource->markInterrupted();
            }
            _enterState(row.to, detail, retryAfter);
            return true;
        }
    }
    qCDebug(NTRIPManagerLog) << "NTRIP event" << ev << "ignored in state" << _connectionStatus;
    return false;
}

void NTRIPManager::_enterState(ConnectionStatus to, const QString& detail, std::chrono::milliseconds retryAfter)
{
    const ConnectionStatus from = _connectionStatus;
    const QString msg = detail.isEmpty() ? _defaultMessageFor(to) : detail;
    if (from != to) {
        _waitingForNetwork = false;
        qCDebug(NTRIPManagerLog) << "NTRIP state" << from << "→" << to << msg;
    }

    // Commit state + message before running entry actions so that a recursive
    // _dispatch() from inside an entry action (e.g. _openSession → ConfigInvalid)
    // observes the already-committed state, not the stale caller value.
    _connectionStatus = to;
    _statusMessage = msg;

    // Entry action runs on every dispatched transition, including self-transitions
    // (e.g. Connecting→Connecting on HotReconfigure).
    _onEnterState(to, retryAfter);
}

QString NTRIPManager::_defaultMessageFor(ConnectionStatus state)
{
    switch (state) {
    case ConnectionStatus::Disconnected:
        return tr("Disconnected");
    case ConnectionStatus::Connecting:
        return tr("Connecting...");
    case ConnectionStatus::Connected:
        return tr("Connected");
    case ConnectionStatus::Reconnecting:
        return tr("Reconnecting...");
    case ConnectionStatus::Error:
        return {};  // Error always carries a detail from the caller.
    }
    return {};
}

void NTRIPManager::_onEnterState(ConnectionStatus to, std::chrono::milliseconds retryAfter)
{
    switch (to) {
    case ConnectionStatus::Disconnected:
    case ConnectionStatus::Error:
        _cancelReconnect();
        _vehicleHoldTask.cancel();
        _stopStreaming();
        _runningConnection = {};
        if (to == ConnectionStatus::Disconnected) {
            _retryExpiryTask.cancel();
            _retryUntilMs.clear();
            _linkBytes = 0;
            _stoppedAtCap = false;
            _correctionSource.reset();
        }
        break;

    case ConnectionStatus::Connecting:
        _cancelReconnect();
        _openSession();
        break;

    case ConnectionStatus::Connected:
        _stats.start();
        _statusMessage = tr("Connected, waiting for a position to report");
        _ggaReporter.start(_transport);
        break;

    case ConnectionStatus::Reconnecting:
        _stopStreaming();
        _scheduleReconnect(retryAfter);
        break;
    }
}

// -----------------------------------------------------------------------------
// Entry-action helpers
// -----------------------------------------------------------------------------

void NTRIPManager::_stopStreaming()
{
    const QPointer<NTRIPTransport> transport = std::exchange(_transport, nullptr);
    if (transport) {
        transport->disconnect(this);
        transport->stop();
        transport->deleteLater();
    }
    _ggaReporter.stop();
    _stats.stop();
}

void NTRIPManager::_scheduleReconnect(std::chrono::milliseconds retryAfter)
{
    if (_deferReconnect()) {
        return;
    }
    if (_reconnectExhausted()) {
        _dispatch(Event::ReconnectGaveUp, tr("Gave up after %1 reconnect attempts: %2").arg(MAX_RECONNECT_ATTEMPTS).arg(_lastFailureDetail));
        return;
    }
    const ExponentialBackoff beforeAttempt = _reconnectBackoff;
    const auto backoff = _reconnectBackoff.next(retryAfter);
    _reconnectAtMs = _scheduler->nowMs() + backoff.count();
    _reconnectTask.schedule(backoff, [this, beforeAttempt]() {
        _countdownTask.cancel();
        if (!_deferReconnect()) {
            _dispatch(Event::ReconnectDue);
        } else if (_waitingForNetwork) {
            // The attempt never ran, so the next one keeps its delay.
            _reconnectBackoff = beforeAttempt;
        }
        _publish();
    });
    // The display follows the monotonic deadline. Updating it never reschedules the actual retry.
    if (backoff > std::chrono::seconds(1)) {
        _countdownTask.scheduleRepeating(std::chrono::seconds(1), [this]() { _publishStatusMessage(); });
    }
}

void NTRIPManager::_cancelReconnect()
{
    _reconnectTask.cancel();
    _countdownTask.cancel();
    _waitingForVehicle = false;
    _waitingForNetwork = false;
}

bool NTRIPManager::_dataCapReached() const
{
    return _configuration.dataCapMB && _linkBytes >= _configuration.dataCapMB * BYTES_PER_MB;
}

bool NTRIPManager::dataLimitWarning() const
{
    const quint64 limit = _configuration.dataCapMB * BYTES_PER_MB;
    return _connectionStatus != ConnectionStatus::Disconnected && _connectionStatus != ConnectionStatus::Error && _linkBytes < limit && _linkBytes >= limit * 4 / 5;
}

QString NTRIPManager::dataUsage() const
{
    if (!_configuration.dataCapMB || _connectionStatus == ConnectionStatus::Disconnected) {
        return {};
    }
    // Round down so a stream still under the limit cannot appear to have reached it.
    const double used = static_cast<double>(_linkBytes / (BYTES_PER_MB / 100)) / 100.0;
    return tr("%1 of %2 MB").arg(used, 0, 'f', 2).arg(_configuration.dataCapMB);
}

void NTRIPManager::_publishUsage()
{
    if (const bool warning = dataLimitWarning(); std::exchange(_notified.dataLimitWarning, warning) != warning) {
        emit dataLimitWarningChanged();
    }
    if (const QString usage = dataUsage(); std::exchange(_notified.dataUsage, usage) != usage) {
        emit dataUsageChanged();
    }
}

void NTRIPManager::_stopAtDataCap()
{
    const QString message = tr("Stopped at the data limit of %1 MB").arg(_configuration.dataCapMB);
    if (_stoppedAtCap) {
        _statusMessage = message;
        return;
    }
    qCWarning(NTRIPManagerLog) << "NTRIP stopped at the data limit of" << _configuration.dataCapMB << "MB";
    _stoppedAtCap = true;
    _dispatch(Event::DataCapReached, message);
}

void NTRIPManager::_onDataReceived(qint64 bytes)
{
    if (bytes <= 0) {
        return;
    }
    const quint64 previous = _linkBytes;
    _linkBytes += static_cast<quint64>(bytes);
    if (_dataCapReached()) {
        _stopAtDataCap();
        _publish();
    } else if (_configuration.dataCapMB && previous / (BYTES_PER_MB / 100) != _linkBytes / (BYTES_PER_MB / 100)) {
        _publishUsage();
    }
}

void NTRIPManager::_resumeReconnect()
{
    if (!_deferReconnect()) {
        _dispatch(Event::ReconnectDue);
    }
}

bool NTRIPManager::_deferReconnect()
{
    if (_shouldWaitForVehicle()) {
        _cancelReconnect();
        _vehicleHoldTask.cancel();
        _waitingForVehicle = true;
        _reconnectBackoff.reset();
        _useEnteredCaster();
        _runningConnection = {};
        _correctionSource.reset();
        _statusMessage = tr("Waiting for a vehicle");
        return true;
    }
    if (_shouldWaitForNetwork()) {
        _waitingForVehicle = false;
        _waitingForNetwork = true;
        _statusMessage = tr("Waiting for network");
        return true;
    }
    return false;
}

void NTRIPManager::setVehicleConnected(bool connected)
{
    if (_shutdown || std::exchange(_vehicleConnected, connected) == connected) {
        return;
    }
    if (connected) {
        _vehicleHoldTask.cancel();
        if (_waitingForVehicle && _isEnabled() && !_dataCapReached()) {
            _resumeReconnect();
            _publish();
        }
    } else if (_configuration.requireVehicle && _connectionStatus != ConnectionStatus::Disconnected && _connectionStatus != ConnectionStatus::Error) {
        // Keep a working stream through a short loss, without opening a new one for an absent vehicle.
        _vehicleHoldTask.schedule(VEHICLE_HOLD, [this]() {
            if (_shouldWaitForVehicle() && !_waitingForVehicle) {
                _dispatch(Event::NoVehicle);
                _publish();
            }
        });
    }
}

bool NTRIPManager::_shouldWaitForNetwork() const
{
    return _networkMonitor && !_networkMonitor->available() && !_casterIsLoopback();
}

bool NTRIPManager::_casterIsLoopback() const
{
    const QString host = _casterConnection().socketHost().trimmed();
    if (host.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0) {
        return true;
    }

    QHostAddress address;
    return address.setAddress(host) && address.isLoopback();
}

void NTRIPManager::_openSession()
{
    _stopStreaming();

    const auto connection = _casterConnection();

    // A vehicle, network or settings change can resume the session before the retry timer fires.
    if (const auto delay = _retryDelay(connection); delay.count() > 0) {
        _dispatch(Event::TransportError, connection.endpoint(), delay);
        return;
    }

    if (_correctionSource && connection == _runningConnection) {
        _correctionSource->markInterrupted();
    }
    _correctionSource.reset();
    if (_correctionManager) {
        _correctionSource = _correctionManager->openSource(GPSCorrectionSettings::Ntrip, correctionSourceInstance(connection));
    }

    if (const QString err = connection.streamValidationError(); !err.isEmpty()) {
        qCWarning(NTRIPManagerLog) << "NTRIP config invalid:" << err << "host=" << connection.host << " port=" << connection.port;
        _dispatch(Event::ConfigInvalid, err);
        return;
    }

    qCDebug(NTRIPManagerLog) << "Starting NTRIP transport: host=" << connection.host << " port=" << connection.port << " mount=" << connection.mountpoint;

    // Replace the generic "Connecting..." with a host-specific message.
    _statusMessage = tr("Connecting to %1...").arg(connection.endpoint());

    if (connection != _runningConnection) {
        _streamServed = false;
    }
    _runningConnection = connection;
    _stats.reset();

    NTRIPTransport* transport = nullptr;
    if (_transportFactory) {
        Configuration attempt = _configuration;
        attempt.connection = connection;
        transport = _transportFactory(attempt, this);
    }
    if (!transport) {
        transport = new NTRIPHttpTransport(connection, this, _scheduler, _casterVersions);
    }
    _transport = transport;

    // Qt still delivers events queued before a transport was retired; they belong to the ended stream.
    const auto isCurrent = [this, guard = QPointer<NTRIPTransport>(transport)]() { return guard && guard == _transport; };

    // Queued: error handling stops and deletes the transport, which must not happen inside the transport's (or its
    // socket's) own signal emission.
    connect(
        transport, &NTRIPTransport::error, this,
        [this, isCurrent](const NTRIPFailure& failure) {
            if (isCurrent()) {
                _onTransportError(failure);
            }
        },
        Qt::QueuedConnection);

    // Direct, so the handshake state precedes any error or frame queued after it. _stopStreaming() disconnects a
    // retired transport before stopping it, so direct signals only ever come from the current one.
    connect(transport, &NTRIPTransport::connected, this, &NTRIPManager::_onTransportConnected);

    // Queued, like errors, so routing and statistics run outside the transport's parse loop and keep their order
    // relative to a queued failure.
    connect(
        transport, &NTRIPTransport::correctionFrameReceived, this,
        [this, isCurrent](const RTCMDecodedFrame& frame) {
            if (isCurrent()) {
                _onCorrectionFrame(frame);
            }
        },
        Qt::QueuedConnection);

    connect(transport, &NTRIPTransport::certificatePinned, this, &NTRIPManager::_onCertificatePinned);

    // Stop at the read crossing the limit, before the session can read more buffered data.
    connect(transport, &NTRIPTransport::dataReceived, this, [this, isCurrent](qint64 bytes) {
        if (isCurrent()) {
            _onDataReceived(bytes);
        }
    });

    transport->start();
    qCDebug(NTRIPManagerLog) << "NTRIP transport started";
}

// -----------------------------------------------------------------------------
// Signal handlers
// -----------------------------------------------------------------------------

void NTRIPManager::_onTransportConnected()
{
    _dispatch(Event::TransportConnected);
    _publish();
}

void NTRIPManager::_onTransportError(const NTRIPFailure& failure)
{
    const auto code = failure.code;
    const auto& detail = failure.detail;
    if (_connectionStatus != ConnectionStatus::Connecting && _connectionStatus != ConnectionStatus::Connected) {
        return;
    }
    qCWarning(NTRIPManagerLog) << "NTRIP error:" << code << detail;
    _lastFailureDetail = detail;

    const bool retryable = isRetryable(code, _streamServed);
    // What is wrong with the entered caster is the user's to see; a saved caster that fails so is left out instead.
    if (!_isEnabled() || (!retryable && !_savedCaster)) {
        _dispatch(Event::TransportFatalError, detail);
        _publish();
        return;
    }
    if (retryable && failure.retryAfter.count() > 0) {
        const auto delay = (std::min) (failure.retryAfter, NTRIPFailure::MAX_RETRY_AFTER);
        _retryUntilMs.insert(_runningConnection.url(false).toString(), _scheduler->nowMs() + delay.count());
        _expireRetryDelays();
    }
    if (!retryable) {
        qCWarning(NTRIPManagerLog) << "Leaving out saved caster" << _savedCaster->name << "until it is updated or the connection restarts";
        _castersLeftOut.append(_savedCaster->connection);
        _goToNextCaster();
    } else if ((++_casterFailures >= FAILOVER_ATTEMPTS || failure.retryAfter.count() > 0) && _configuration.failover) {
        _goToNextCaster();
    }
    const auto retryAfter = _retryDelay(_casterConnection());
    const auto backoffMs = _reconnectBackoff.peek(retryAfter).count();
    qCDebug(NTRIPManagerLog) << "NTRIP reconnecting in" << backoffMs << "ms (attempt" << (_reconnectBackoff.attempts() + 1) << ")";
    _dispatch(Event::TransportError, detail, retryAfter);
    _publish();
}

const NTRIPConnectionConfig& NTRIPManager::_casterConnection() const
{
    return _savedCaster ? _savedCaster->connection : _configuration.connection;
}

QString NTRIPManager::_failoverIssue(qsizetype index) const
{
    const auto& casters = _configuration.savedCasters;
    const auto& saved = casters.at(index).connection;
    if (const QString error = saved.streamValidationError(); !error.isEmpty()) {
        return error;
    }
    const QUrl url = saved.url();
    if (!url.isValid() || url.host().isEmpty()) {
        return tr("Invalid caster address.");
    }
    if (saved.useTls && saved.allowSelfSignedCerts && !saved.validCertificatePin(saved.pinnedCertificate)) {
        return tr("Connect to this caster first and save it again after trusting its certificate.");
    }
    if (sameStream(saved, _configuration.connection)) {
        return tr("This profile matches the primary connection.");
    }
    if (std::ranges::any_of(_castersLeftOut, [&saved](const auto& rejected) { return sameBackup(saved, rejected); })) {
        return tr("This caster rejected the connection. Update its settings or reconnect to try again.");
    }
    for (qsizetype earlier = 0; earlier < index; ++earlier) {
        if (sameBackup(saved, casters.at(earlier).connection)) {
            return tr("This profile duplicates an earlier backup.");
        }
    }
    return {};
}

void NTRIPManager::_refreshFailoverIssues()
{
    QStringList issues;
    for (qsizetype index = 0; index < _configuration.savedCasters.size(); ++index) {
        QString reason = _failoverIssue(index);
        if (reason.isEmpty() && _retryDelay(_configuration.savedCasters.at(index).connection).count() > 0) {
            reason = tr("The caster asked QGC to wait before retrying.");
        }
        issues.append(reason);
    }
    if (_failoverIssues != issues) {
        _failoverIssues = std::move(issues);
        emit failoverIssuesChanged();
    }
}

std::chrono::milliseconds NTRIPManager::_retryDelay(const NTRIPConnectionConfig& connection) const
{
    // All accounts and mountpoints on this endpoint share the caster's Retry-After.
    if (_retryUntilMs.isEmpty()) {
        return {};
    }
    const qint64 deadline = _retryUntilMs.value(connection.url(false).toString());
    return std::chrono::milliseconds{(std::max<qint64>) (0, deadline - _scheduler->nowMs())};
}

void NTRIPManager::_expireRetryDelays()
{
    const qint64 now = _scheduler->nowMs();
    _retryUntilMs.removeIf([now](auto it) { return it.value() <= now; });
    if (!_retryUntilMs.isEmpty()) {
        const auto first = std::min_element(_retryUntilMs.cbegin(), _retryUntilMs.cend());
        _retryExpiryTask.schedule(std::chrono::milliseconds{*first - now}, [this]() {
            _expireRetryDelays();
            _refreshFailoverIssues();
        });
    }
}

void NTRIPManager::_goToNextCaster()
{
    // The primary is at -1. Walk one full cycle in priority order, including the current caster last.
    const auto& casters = _configuration.savedCasters;
    const qsizetype current = _savedCaster ? casters.indexOf(*_savedCaster) : -1;
    qsizetype best = current;
    auto shortest = std::chrono::milliseconds::max();
    qsizetype next = current;
    do {
        next = next + 1 == casters.size() ? -1 : next + 1;
        if (next >= 0 && !_failoverIssue(next).isEmpty()) {
            continue;
        }
        const auto delay = _retryDelay(next < 0 ? _configuration.connection : casters.at(next).connection);
        if (delay < shortest) {
            best = next;
            shortest = delay;
            if (delay.count() == 0) {
                break;
            }
        }
    } while (next != current);

    const auto selected = best < 0 ? std::nullopt : std::optional(casters.at(best));
    if (_savedCaster == selected) {
        return;
    }
    _savedCaster = selected;
    _casterFailures = 0;
    _streamServed = false;
}

void NTRIPManager::_useEnteredCaster()
{
    _savedCaster.reset();
    _casterFailures = 0;
    _streamServed = false;
}

void NTRIPManager::_onCertificatePinned(const QString& pin)
{
    // The stored pin is the entered caster's. A saved caster is used only with its own, so it reports none.
    if (_savedCaster || _runningConnection != _configuration.connection) {
        return;
    }
    // The running transport already trusts the certificate, so storing its pin must not reconnect.
    _runningConnection.pinnedCertificate = pin;
    _setPinnedCertificate(pin);
}

void NTRIPManager::_setPinnedCertificate(const QString& pin)
{
    QString& pinned = _configuration.connection.pinnedCertificate;
    if (pinned == pin) {
        return;
    }
    pinned = pin;
    emit certificatePinChanged(pin);
}

void NTRIPManager::_onCorrectionFrame(const RTCMDecodedFrame& frame)
{
    // Only corrections show the caster serves this stream; one that accepts and then drops must keep backing off.
    _casterFailures = 0;
    _streamServed = true;
    _reconnectBackoff.reset();
    // The filter only controls routing. Every valid frame is evidence of a healthy caster stream.
    if (_correctionSource && _messageIds && (_messageIds->isEmpty() || _messageIds->contains(frame.messageId))) {
        _correctionSource->submit(frame.data, frame.receivedAtMs);
    }
    const bool first = _stats.messagesReceived() == 0;
    _stats.recordMessage(frame.data.size(), frame.messageId, frame.receivedAtMs);
    if (first && _connectionStatus == ConnectionStatus::Connected) {
        _statusMessage = _defaultMessageFor(ConnectionStatus::Connected);
        _publish();
    }
}

void NTRIPManager::_refreshMessageFilterError()
{
    QString error;
    if (!_messageIds) {
        error = tr("No NTRIP corrections are forwarded. Enter RTCM message IDs from 1 to 4095 separated by commas, or leave the filter blank.");
    } else if (!_messageIds->isEmpty() && _connectionStatus == ConnectionStatus::Connected) {
        auto recent = _stats.recentMessageIds();
        if (!recent.isEmpty() && std::ranges::none_of(recent, [this](int id) { return _messageIds->contains(id); })) {
            std::ranges::sort(recent);
            QStringList names;
            constexpr qsizetype MAX_DISPLAYED_IDS = 8;
            for (const int id : recent.first((std::min) (recent.size(), MAX_DISPLAYED_IDS))) {
                names.append(QString::number(id));
            }
            if (recent.size() > names.size()) {
                names.append(QStringLiteral("..."));
            }
            //: %1 is a list of RTCM message IDs received from the caster.
            error = tr("The RTCM filter matches none of the recently received NTRIP messages (%1).").arg(names.join(QStringLiteral(", ")));
        }
    }
    if (std::exchange(_messageFilterError, error) != error) {
        emit messageFilterErrorChanged();
    }
}

void NTRIPManager::_applyConfiguration()
{
    if (_shutdown) {
        return;
    }
    const bool reconfigure = std::exchange(_reconfigureStream, false);
    if (!_configuration.requireVehicle) {
        _vehicleHoldTask.cancel();
    }
    const bool isActive = (_connectionStatus == ConnectionStatus::Connecting || _connectionStatus == ConnectionStatus::Connected);

    if (!_isEnabled()) {
        _reconnectBackoff.reset();
        _stop();
    } else if (_dataCapReached()) {
        if (_stoppedAtCap || _connectionStatus != ConnectionStatus::Error) {
            _stopAtDataCap();
        }
    } else if (!isActive && (reconfigure || _stoppedAtCap || _connectionStatus == ConnectionStatus::Disconnected)) {
        _stoppedAtCap = false;
        _start();
    } else if (_waitingForVehicle) {
        _resumeReconnect();
    } else if (_shouldWaitForVehicle() && (isActive || _connectionStatus == ConnectionStatus::Reconnecting) && (reconfigure || !_vehicleHoldTask.active())) {
        _dispatch(Event::NoVehicle);
    } else if (isActive && reconfigure && (_savedCaster || _configuration.connection != _runningConnection)) {
        _useEnteredCaster();
        _reconnectBackoff.reset();
        qCDebug(NTRIPManagerLog) << "NTRIP transport-affecting setting changed, reconnecting";
        _dispatch(Event::HotReconfigure);
    }
    _publish();
}
