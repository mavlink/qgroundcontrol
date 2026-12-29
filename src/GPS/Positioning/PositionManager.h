#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <limits>
#include <memory>
#include <optional>

#include <QtCore/QObject>
#include <QtCore/QPermissions>
#include <QtCore/QPointer>
#include <QtPositioning/QGeoCoordinate>
#include <QtPositioning/QGeoPositionInfoSource>
#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSSourceHealth.h"
#include "GeomagneticField.h"
#include "ScheduledTask.h"

class DeviceSatellites;
class GPSPositionSourceHandle;

/// Chooses the ground-station position between a GNSS receiver and this device's position source, and publishes it.
/// Automatic mode prefers a usable receiver, returning to it only after it has stayed usable for RECOVERY_DELAY; the
/// pinned modes publish only observations made after the selection. init() requests location permission and binds the
/// platform source; tests bind their own with setInternalPositionSource() instead. Use from the manager's thread only.
///
/// Only the selected receiver can supply a position. If the dedicated receiver goes silent, Automatic may use
/// this device and ReceiverOnly publishes no position. Neither substitutes the RTK base antenna.
class PositionManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by QGroundControl")

    // clang-format off
    Q_PROPERTY(SelectedSource selectedSource                READ selectedSource                NOTIFY selectionChanged                     FINAL)
    Q_PROPERTY(QString        selectedSourceName            READ selectedSourceName            NOTIFY selectionChanged                     FINAL)
    Q_PROPERTY(QString        sourceStatusText              READ sourceStatusText              NOTIFY selectionChanged                     FINAL)
    Q_PROPERTY(QString        satellitesText                READ satellitesText                NOTIFY satellitesTextChanged                FINAL)
    Q_PROPERTY(QGeoCoordinate gcsPosition                   READ gcsPosition                   NOTIFY gcsPositionChanged                   FINAL)
    Q_PROPERTY(QGeoCoordinate gcsMarkerPosition             READ gcsMarkerPosition             NOTIFY gcsMarkerPositionChanged             FINAL)
    Q_PROPERTY(qreal          gcsHeading                    READ gcsHeading                    NOTIFY gcsHeadingChanged                    FINAL)
    Q_PROPERTY(HeadingSource  gcsHeadingSource              READ gcsHeadingSource              NOTIFY gcsHeadingChanged                    FINAL)
    Q_PROPERTY(qreal          gcsPositionHorizontalAccuracy READ gcsPositionHorizontalAccuracy NOTIFY gcsPositionHorizontalAccuracyChanged FINAL)
    // clang-format on

    friend class PositionManagerTest;
    friend class GPSPositionSourceHandle;

public:
    /// Values of RTKSettings::gcsPositionSource.
    enum class SourceMode
    {
        Automatic = 0,
        ReceiverOnly = 1,
        InternalOnly = 2,
    };
    Q_ENUM(SourceMode)

    enum class SelectedSource
    {
        None,
        Receiver,
        Internal,
    };
    Q_ENUM(SelectedSource)

    /// In order of preference.
    enum class HeadingSource
    {
        None,
        /// The antennas of a dual-antenna receiver.
        Antennas,
        Course,
        Compass,
    };
    Q_ENUM(HeadingSource)

    /// The receivers that register their position.
    enum class Receiver
    {
        /// The receiver of the GNSS Receiver settings: an RTK base station, or a passive receiver.
        Rtk,
        /// The position receiver, which is never configured and only provides the ground station position.
        Position,
    };
    Q_ENUM(Receiver)

    enum class SourceStatus
    {
        NoSource,
        PermissionRequired,
        PermissionDenied,
        /// Only the approximate location is allowed, which is too coarse to use.
        PreciseLocationDenied,
        BackendUnavailable,
        WaitingForFix,
        Active,
        Stale,
        InvalidFix,
        /// The receiver is set up as a base, whose position does not follow it.
        HeldPosition,
    };
    Q_ENUM(SourceStatus)

    /// Creates a position source parented to @a parent, or returns null.
    using SourceFactory = std::function<QGeoPositionInfoSource*(QObject* parent)>;

    struct Configuration
    {
        SourceMode sourceMode = SourceMode::Automatic;
        /// Selected independently of connection state.
        Receiver receiver = Receiver::Rtk;
        /// From the direction between the receiver's antennas to the one the ground station faces, clockwise.
        double headingOffsetDegrees = 0;
        bool operator==(const Configuration&) const = default;
    };

    static constexpr std::chrono::milliseconds RECOVERY_DELAY{5000};
    static constexpr std::chrono::hours LAST_KNOWN_POSITION_MAXIMUM_AGE{1};

    explicit PositionManager(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr);
    ~PositionManager() override;

    /// Ignored after shutdown().
    void setConfiguration(const Configuration& configuration);

    const Configuration& configuration() const { return _configuration; }

    /// Creates the platform source once location permission is granted; without a factory, or when it returns null,
    /// Qt's default source is used.
    void setPlatformSourceFactory(SourceFactory factory);

    void init();
    /// Releases the position sources and ignores later configuration; init() does not restart them.
    void shutdown();

    SelectedSource selectedSource() const { return _selectedSource; }

    QString selectedSourceName() const;

    SourceStatus sourceStatus() const { return _sourceStatus; }

    QString sourceStatusText() const;

    /// The satellites the selected source receives. Empty while they are unknown.
    QString satellitesText() const;

    /// Borrows this device's position source, which runs unless the mode is ReceiverOnly. The application owns
    /// permission requests and source creation; @a custom marks a plugin-provided source. @a altitudeDatum is the
    /// datum of the source's altitudes, applied to fixes that report their vertical accuracy.
    void setInternalPositionSource(QGeoPositionInfoSource* source, SourceStatus status, bool custom = false, GPSAltitudeDatum altitudeDatum = GPSAltitudeDatum::Unknown);

    /// The receiver publishes observations through @a producer and runs independently of selection; its observations
    /// must carry @a sessionId when it is nonzero. The binding lasts until the returned handle is destroyed, and
    /// replaces that of the same @a receiver only. Null without a producer.
    [[nodiscard]] std::unique_ptr<GPSPositionSourceHandle> registerReceiver(GPSSourceHealth* producer, quint64 sessionId = 0, Receiver receiver = Receiver::Rtk);

    QGeoCoordinate gcsPosition() const { return _published.position; }

    /// For the map marker only: the current position, otherwise the last one published by a source the mode allows. Starts
    /// at the recent position the platform remembers, if any.
    QGeoCoordinate gcsMarkerPosition() const { return _published.markerPosition; }

    /// The direction this device faces, in degrees clockwise from magnetic north, or NaN while it is unknown, and the
    /// magnetic field it was measured in. The heading is used only where that field matches the Earth's.
    void setCompassReading(qreal heading, const MagneticFieldStrength& field);

    /// The heading of a dual-antenna receiver, otherwise course over ground while moving or the direction this device
    /// faces; NaN when none is known.
    qreal gcsHeading() const { return _published.heading; }

    HeadingSource gcsHeadingSource() const { return _published.headingSource; }

    qreal gcsPositionHorizontalAccuracy() const { return _published.horizontalAccuracy; }

    std::optional<GPSObservation> acceptedObservation(GPSObservation::PositionUse use = GPSObservation::PositionUse::GroundStation,
                                                      std::optional<std::chrono::milliseconds> maximumAge = std::nullopt) const;

    QGeoPositionInfoSource::Error gcsPositioningError() const { return _gcsPositioningError; }

signals:
    void selectionChanged();
    void satellitesTextChanged();
    void gcsPositionChanged(QGeoCoordinate gcsPosition);
    /// The selected source reported a usable position, even if it is the same as before.
    void gcsPositionReported();
    void gcsMarkerPositionChanged(QGeoCoordinate position);
    void gcsHeadingChanged(qreal gcsHeading);
    void gcsPositionHorizontalAccuracyChanged(qreal gcsPositionHorizontalAccuracy);

private:
    struct Publication
    {
        QGeoCoordinate position;
        QGeoCoordinate markerPosition{};
        qreal course = qQNaN();
        qreal antennaHeading = qQNaN();
        qreal heading = qQNaN();
        HeadingSource headingSource = HeadingSource::None;
        qreal horizontalAccuracy = std::numeric_limits<qreal>::infinity();
    };

    void _setInternalPositionStatus(SourceStatus status);
    /// Health of the source bound for @a kind, or null when none is.
    GPSSourceHealth* _sourceHealth(SelectedSource kind) const;
    /// Returns the token of this binding; the observers it notifies may already have replaced it.
    quint64 _setReceiver(Receiver receiver, GPSSourceHealth* producer, quint64 sessionId);
    void _retireReceiver(Receiver receiver, quint64 token);
    void _releaseDevice();
    void _setLastKnownPosition(const QGeoCoordinate& position, SelectedSource source);
    void _forgetLastKnownPosition(SelectedSource source);
    void _setDeviceActive(bool active);
    void _devicePositionUpdated(const QGeoPositionInfo& position);
    void _deviceErrorOccurred(QGeoPositionInfoSource::Error error);
    void _bindingChanged(SelectedSource kind);
    /// Re-evaluates selection, publication and status, then notifies changes. @a reporter has a new observation.
    void _update(SelectedSource reporter = SelectedSource::None);
    SelectedSource _choose();
    void _republish();
    void _updateStatus();
    bool _usingDeviceFallback() const;
    bool _receiverHoldsPosition() const;
    void _updateHeading();
    void _setHeading(qreal heading, HeadingSource source);
    void _emitChanges();
    void _setPositioningError(QGeoPositionInfoSource::Error error);
    std::optional<GPSObservation> _accepted(SelectedSource kind, GPSObservation::PositionUse use = GPSObservation::PositionUse::GroundStation,
                                            std::optional<std::chrono::milliseconds> maximumAge = std::nullopt) const;
    void _setupPositionSources();
    void _handlePermissionStatus(Qt::PermissionStatus permissionStatus);
    void _checkPermission();
    /// Location access can be granted, or location switched on, in the system settings while the application runs.
    void _recheckDeviceAccess();
    void _restartDevice();

    struct ReceiverBinding
    {
        QPointer<GPSSourceHealth> health;
        quint64 session = 0;
        quint64 token = 0;
    };

    ReceiverBinding& _binding(Receiver receiver) { return _receivers[static_cast<size_t>(receiver)]; }

    const ReceiverBinding& _receiverSource() const { return _receivers[static_cast<size_t>(_configuration.receiver)]; }

    RuntimeScheduler* const _scheduler;
    ScheduledTask _recoveryTask;
    ScheduledTask _lastKnownExpiryTask;
    std::optional<qint64> _receiverUsableSinceMs;

    std::array<ReceiverBinding, 2> _receivers;

    QPointer<QGeoPositionInfoSource> _device;
    GPSSourceHealth* const _deviceHealth;
    DeviceSatellites* const _deviceSatellites;
    bool _deviceActive = false;
    bool _usingPluginSource = false;
    GPSAltitudeDatum _deviceAltitudeDatum = GPSAltitudeDatum::Unknown;
    SourceStatus _platformStatus = SourceStatus::NoSource;

    Configuration _configuration;
    SelectedSource _selectedKind = SelectedSource::Internal;
    QPointer<GPSSourceHealth> _currentHealth;
    bool _reselect = false;
    quint64 _selectionRevision = 0;
    bool _authorized = false;

    SelectedSource _selectedSource = SelectedSource::None;
    SourceStatus _sourceStatus = SourceStatus::NoSource;
    QGeoPositionInfoSource::Error _gcsPositioningError = QGeoPositionInfoSource::NoError;
    Publication _published;
    QGeoCoordinate _lastKnownPosition;
    SelectedSource _lastKnownSource = SelectedSource::None;
    /// What the source last knew when it was started, until its first report.
    QGeoPositionInfo _positionBeforeStart;
    qreal _compassHeading = qQNaN();
    MagneticFieldStrength _compassField;

    struct Notified
    {
        struct Selection
        {
            SelectedSource source = SelectedSource::None;
            SourceStatus status = SourceStatus::NoSource;
            QString name;
            QString statusText;
            bool operator==(const Selection&) const = default;
        } selection;

        QString satellitesText;
        Publication publication;
    } _notified;

    SourceFactory _platformSourceFactory;
    /// Replaced by tests.
    std::function<Qt::PermissionStatus(QLocationPermission::Accuracy)> _permissionStatus;
    bool _shutdown = false;
};

/// A receiver binding of PositionManager. Destroying it, on the manager's thread, retires that binding only, never a
/// newer one.
class GPSPositionSourceHandle
{
public:
    ~GPSPositionSourceHandle();
    Q_DISABLE_COPY_MOVE(GPSPositionSourceHandle)

private:
    friend class PositionManager;
    GPSPositionSourceHandle(PositionManager* manager, PositionManager::Receiver receiver, quint64 token);

    const QPointer<PositionManager> _manager;
    const PositionManager::Receiver _receiver;
    const quint64 _token;
};
