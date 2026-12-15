#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/QtQmlIntegration>

#include "ExponentialBackoff.h"
#include "NTRIPConfiguration.h"
#include "NTRIPConnectionStats.h"
#include "NTRIPGgaReporter.h"
#include "NTRIPSourceTableController.h"
#include "NTRIPTransport.h"
#include "ScheduledTask.h"

class GPSCorrectionManager;
class GPSCorrectionSourceHandle;
class QGCNetworkAvailabilityMonitor;
class RuntimeScheduler;

/// The RTCM message filter as the settings store it: comma-separated message IDs, empty for every message.
struct NTRIPRTCMFilterConfig
{
    QString whitelist;
    bool operator==(const NTRIPRTCMFilterConfig&) const = default;

    /// An empty set allows all IDs; an invalid filter allows none.
    [[nodiscard]] std::optional<QSet<int>> messageIds() const;
};

/// Services an NTRIPManager uses, which must outlive it.
struct NTRIPManagerDependencies
{
    /// Receives the stream as the NTRIP correction source.
    GPSCorrectionManager* corrections = nullptr;
    /// Reconnects wait for a network while it reports none.
    QGCNetworkAvailabilityMonitor* network = nullptr;
};

/// Manages the NTRIP caster connection lifecycle as an explicit event-driven
/// state machine. All connection state changes flow through `_dispatch()` and
/// the transition table in NTRIPManager.cc — there is no second, internal
/// state enum. Entry actions own per-state side effects: each Connecting entry
/// opens a new transport and registers it as the NTRIP correction source,
/// teardown retires both, and the manager schedules reconnects.
class NTRIPManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the GPS manager")
    Q_MOC_INCLUDE("NTRIPConnectionStats.h")

    // clang-format off
    Q_PROPERTY(NTRIPSourceTableController* sourceTableController READ sourceTableController CONSTANT FINAL)
    Q_PROPERTY(NTRIPConnectionStats*       connectionStats       READ connectionStats       CONSTANT FINAL)

    Q_PROPERTY(ConnectionStatus connectionStatus     READ connectionStatus     NOTIFY connectionStatusChanged   FINAL)
    Q_PROPERTY(QString          statusMessage        READ statusMessage        NOTIFY statusMessageChanged      FINAL)
    /// Short connection state for compact views.
    Q_PROPERTY(QString          connectionStatusText READ connectionStatusText NOTIFY connectionStatusChanged   FINAL)
    Q_PROPERTY(QString          streamMountpoint     READ streamMountpoint     NOTIFY streamMountpointChanged   FINAL)
    Q_PROPERTY(QString          securityWarning      READ securityWarning      NOTIFY securityWarningChanged    FINAL)
    Q_PROPERTY(QString          ggaSource            READ ggaSource            NOTIFY ggaSourceChanged          FINAL)
    Q_PROPERTY(QString          dataUsage            READ dataUsage            NOTIFY dataUsageChanged          FINAL)
    Q_PROPERTY(bool             dataLimitWarning     READ dataLimitWarning     NOTIFY dataLimitWarningChanged   FINAL)
    Q_PROPERTY(QStringList      failoverIssues       READ failoverIssues       NOTIFY failoverIssuesChanged     FINAL)
    Q_PROPERTY(QString          activeBackup         READ activeBackup         NOTIFY activeBackupChanged       FINAL)
    Q_PROPERTY(QString          messageFilterError   READ messageFilterError   NOTIFY messageFilterErrorChanged FINAL)
    // clang-format on

    friend class NTRIPManagerTest;
    friend class NTRIPDataUsageTest;

public:
    /// Public connection status. Numeric values are stable — QML binds against them.
    enum class ConnectionStatus
    {
        Disconnected = 0,
        Connecting = 1,
        Connected = 2,
        Reconnecting = 3,
        Error = 4
    };
    Q_ENUM(ConnectionStatus)

    /// Internal state-machine events, public only so the log names them. Each represents an external stimulus; the
    /// transition table in _dispatch() maps (state, event) to the next state.
    enum class Event
    {
        StartRequested,       ///< Settings enable went true, or the user retried an error.
        StopRequested,        ///< Settings enable went false, or the manager shut down.
        ConfigInvalid,        ///< Connection configuration failed validation.
        TransportConnected,   ///< NTRIPTransport emitted connected().
        TransportError,       ///< NTRIPTransport emitted a retryable error.
        TransportFatalError,  ///< NTRIPTransport emitted a non-retryable error.
        ReconnectDue,         ///< The reconnect delay elapsed or the network returned.
        ReconnectGaveUp,      ///< The reconnect attempt ceiling was reached.
        NoVehicle,            ///< Vehicle-only streaming has no connected vehicle.
        DataCapReached,       ///< Reached the configured stream download limit.
        HotReconfigure,       ///< Transport-affecting setting changed while connected; reconnect in place.
    };
    Q_ENUM(Event)

    struct SavedCaster
    {
        QString name;
        NTRIPConnectionConfig connection;
        bool operator==(const SavedCaster&) const = default;
    };

    /// The NTRIP settings as values; the application's settings binding supplies them.
    struct Configuration
    {
        bool enabled = false;
        NTRIPConnectionConfig connection;
        NTRIPRTCMFilterConfig filter;
        NTRIPGgaReporter::Configuration gga;
        QString version1Casters = {};
        bool failover = false;
        QList<SavedCaster> savedCasters = {};
        bool requireVehicle = false;
        quint32 dataCapMB = 0;  ///< Incoming bytes per run in decimal megabytes. Zero disables the limit.
        bool operator==(const Configuration&) const = default;
    };

    using Dependencies = NTRIPManagerDependencies;

    explicit NTRIPManager(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr, const Dependencies& dependencies = {});
    ~NTRIPManager() override;

    /// Applies the configuration; call once the position providers are installed.
    void init();
    /// Connection changes are debounced after init(). GGA and routing filter changes apply without reconnecting.
    void setConfiguration(const Configuration& configuration);

    const Configuration& configuration() const { return _configuration; }

    ConnectionStatus connectionStatus() const { return _connectionStatus; }

    QString connectionStatusText() const;

    QString statusMessage() const;
    QString streamMountpoint() const { return _runningConnection.mountpoint; }

    /// Set while a connected stream sends its credentials without TLS.
    QString securityWarning() const;

    QString ggaSource() const { return _ggaReporter.currentSource(); }

    /// Reports whether any vehicle is connected, independently of the active GGA source.
    void setVehicleConnected(bool connected);
    QString dataUsage() const;

    bool dataLimitWarning() const;
    /// One reason per saved caster in priority order. Empty entries are ready for failover.
    QStringList failoverIssues() const { return _failoverIssues; }
    QString activeBackup() const { return _connectionStatus == ConnectionStatus::Connected && _savedCaster ? _savedCaster->name : QString(); }

    QString messageFilterError() const { return _messageFilterError; }

    NTRIPSourceTableController* sourceTableController() { return &_sourceTableController; }

    NTRIPConnectionStats* connectionStats() { return &_stats; }

    /// Fetches the caster's mountpoints, ordered by distance from @a sortCoordinate; an invalid coordinate keeps the
    /// caster's order.
    Q_INVOKABLE void fetchMountpoints(const QGeoCoordinate& sortCoordinate = QGeoCoordinate());

    /// Creates the transport of one connection attempt, parented to @a parent; null opens an NTRIPHttpTransport.
    using TransportFactory = std::function<NTRIPTransport*(const Configuration& configuration, QObject* parent)>;

    /// An empty factory restores NTRIPHttpTransport for every attempt.
    void setTransportFactory(TransportFactory factory) { _transportFactory = std::move(factory); }

    void setGgaPositionProvider(NTRIPGgaReporter::PositionSource source, NTRIPGgaReporter::PositionProvider provider);

    /// Retry a user-visible error, preserving the enabled setting for subsequent automatic retries.
    Q_INVOKABLE void retryNTRIP();
    /// Permanently retire this manager, including deferred settings work.
    void shutdown();

signals:
    void connectionStatusChanged();
    void streamMountpointChanged();
    void statusMessageChanged();
    void securityWarningChanged();
    void ggaSourceChanged();
    void dataUsageChanged();
    void dataLimitWarningChanged();
    void failoverIssuesChanged();
    void activeBackupChanged();
    void messageFilterErrorChanged();
    /// Retrying after an error turns the saved connection on.
    void enableRequested();
    /// The trusted self-signed caster certificate changed, or was forgotten (empty); the settings should store it.
    void certificatePinChanged(const QString& pin);
    void version1CastersChanged(const QString& casters);

private:
    /// What the change signals last announced.
    struct Notified
    {
        ConnectionStatus status = ConnectionStatus::Disconnected;
        QString message;
        QString streamMountpoint;
        QString activeBackup;
        QString dataUsage;
        bool dataLimitWarning = false;
        QString securityWarning;
    };

    /// Emits one change signal for each property that differs from what the signals last announced. Public operations
    /// and event handlers call it once the state machine has settled, so observers never see a half-entered state.
    void _publish();
    void _publishStatusMessage();
    /// Starts with a fresh retry budget, unless already connecting or connected, and publishes the result.
    void _start();
    /// Stops, cancelling deferred settings work and reconnects, and publishes the result.
    void _stop();

    /// Dispatch an event. Returns true if a transition was found and taken.
    /// Events with no matching row for the current state are ignored (debug log).
    bool _dispatch(Event ev, const QString& detail = {}, std::chrono::milliseconds retryAfter = {});

    /// Commit a state change before invoking entry actions, so recursive dispatches from entry
    /// actions observe the new state.
    void _enterState(ConnectionStatus to, const QString& detail, std::chrono::milliseconds retryAfter = {});

    /// Per-state side effects (open or retire the transport, schedule reconnect, etc.).
    void _onEnterState(ConnectionStatus to, std::chrono::milliseconds retryAfter);

    /// Default user-visible message for a state. Callers may override via detail.
    static QString _defaultMessageFor(ConnectionStatus state);

    /// Stops the previous stream, validates the configuration, then opens a new transport and registers it as the
    /// NTRIP correction source.
    void _openSession();
    /// Ends the correction source, retires the transport, and stops GGA and statistics.
    void _stopStreaming();

    // The single-shot reconnect timer fires ReconnectDue; a failure after the attempt ceiling fires ReconnectGaveUp.
    static constexpr int MAX_RECONNECT_ATTEMPTS = 100;

    void _scheduleReconnect(std::chrono::milliseconds retryAfter = {});

    void _cancelReconnect();

    // Consecutive retryable failures without a correction before trying another caster.
    static constexpr int FAILOVER_ATTEMPTS = 3;
    const NTRIPConnectionConfig& _casterConnection() const;
    QString _failoverIssue(qsizetype index) const;
    void _refreshFailoverIssues();
    std::chrono::milliseconds _retryDelay(const NTRIPConnectionConfig& connection) const;
    void _expireRetryDelays();
    void _goToNextCaster();
    void _useEnteredCaster();

    static constexpr std::chrono::seconds VEHICLE_HOLD{10};
    bool _shouldWaitForVehicle() const { return _configuration.requireVehicle && !_vehicleConnected; }
    bool _deferReconnect();
    void _resumeReconnect();
    static constexpr quint64 BYTES_PER_MB = 1'000'000;
    static constexpr quint64 _hundredthsOfMB(quint64 bytes) { return bytes / (BYTES_PER_MB / 100); }
    bool _dataCapReached() const;
    void _stopAtDataCap();
    void _onDataReceived(qint64 bytes);
    void _publishUsage();

    bool _shouldWaitForNetwork() const;
    bool _casterIsLoopback() const;

    bool _reconnectExhausted() const { return _reconnectBackoff.attempts() >= MAX_RECONNECT_ATTEMPTS; }

    void _onTransportConnected();
    void _onTransportError(const NTRIPFailure& failure);
    void _onCertificatePinned(const QString& pin);
    void _setPinnedCertificate(const QString& pin);
    void _onCorrectionFrame(const RTCMDecodedFrame& frame);
    void _refreshMessageFilterError();
    /// Brings the connection in line with the latest configuration.
    void _applyConfiguration();

    bool _isEnabled() const { return _configuration.enabled; }

    RuntimeScheduler* const _scheduler;
    ScheduledTask _settingsDebounceTask;
    ScheduledTask _vehicleHoldTask;
    ScheduledTask _reconnectTask;
    ScheduledTask _countdownTask;
    ScheduledTask _retryExpiryTask;
    NTRIPGgaReporter _ggaReporter;
    NTRIPConnectionStats _stats;

    ConnectionStatus _connectionStatus = ConnectionStatus::Disconnected;
    QString _statusMessage;
    Notified _notified;

    TransportFactory _transportFactory;
    QPointer<NTRIPTransport> _transport;
    /// The stream's registration as the NTRIP correction source.
    std::unique_ptr<GPSCorrectionSourceHandle> _correctionSource;

    const QPointer<GPSCorrectionManager> _correctionManager;
    const QPointer<QGCNetworkAvailabilityMonitor> _networkMonitor;

    Configuration _configuration;
    NTRIPConnectionConfig _runningConnection;
    std::optional<QSet<int>> _messageIds = QSet<int>{};
    QString _messageFilterError;

    const std::shared_ptr<NTRIPCasterVersions> _casterVersions;
    NTRIPSourceTableController _sourceTableController;

    static constexpr std::chrono::milliseconds SETTINGS_DEBOUNCE{250};
    ExponentialBackoff _reconnectBackoff{std::chrono::seconds(1), 2, std::chrono::seconds(30), NTRIPFailure::MAX_RETRY_AFTER};
    QString _lastFailureDetail;  ///< The latest transport failure, for the give-up message.
    qint64 _reconnectAtMs = 0;
    std::optional<SavedCaster> _savedCaster;
    QList<NTRIPConnectionConfig> _castersLeftOut;
    QStringList _failoverIssues;
    QHash<QString, qint64> _retryUntilMs;
    int _casterFailures = 0;
    bool _streamServed = false;
    quint64 _linkBytes = 0;
    bool _vehicleConnected = false;
    bool _waitingForVehicle = false;
    bool _stoppedAtCap = false;
    bool _reconfigureStream = false;
    bool _waitingForNetwork = false;
    bool _initialized = false;
    bool _shutdown = false;
};
