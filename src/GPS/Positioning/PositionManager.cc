#include "PositionManager.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QSignalBlocker>
#include <QtGui/QGuiApplication>
#include <QtPositioning/QGeoSatelliteInfoSource>

#include "DeviceSatellites.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"

#if defined(Q_OS_WIN)
#include "WindowsLocationAccess.h"
#endif

QGC_LOGGING_CATEGORY(PositionManagerLog, "GPS.Positioning.PositionManager")

namespace {

/// The datum of the altitudes Qt's default position source reports on this platform.
constexpr GPSAltitudeDatum platformAltitudeDatum()
{
#if defined(Q_OS_ANDROID)
    // The Android backend reports WGS84 ellipsoid height while its useMslAltitude parameter is false. With it set, the
    // backend falls back to that height without saying so when its conversion fails.
    return GPSAltitudeDatum::Ellipsoid;
#elif defined(Q_OS_DARWIN) || defined(Q_OS_WIN)
    // Core Location reports altitude above mean sea level, and the Windows backend omits any other altitude.
    return GPSAltitudeDatum::MeanSeaLevel;
#else
    return GPSAltitudeDatum::Unknown;
#endif
}

}  // namespace

GPSPositionSourceHandle::GPSPositionSourceHandle(PositionManager* manager, PositionManager::Receiver receiver, quint64 token)
    : _manager(manager)
    , _receiver(receiver)
    , _token(token)
{}

GPSPositionSourceHandle::~GPSPositionSourceHandle()
{
    if (_manager) {
        _manager->_retireReceiver(_receiver, _token);
    }
}

PositionManager::PositionManager(QObject* parent, RuntimeScheduler* scheduler)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
    , _recoveryTask(_scheduler, this)
    , _lastKnownExpiryTask(_scheduler, this)
    , _deviceHealth(new GPSSourceHealth(this, _scheduler))
    , _deviceSatellites(new DeviceSatellites(_deviceHealth, _scheduler, this))
{
    qCDebug(PositionManagerLog) << this;
    connect(_deviceHealth, &GPSSourceHealth::positionChanged, this, [this]() { _update(SelectedSource::Internal); });
    connect(_deviceHealth, &GPSSourceHealth::satellitesChanged, this, &PositionManager::_emitChanges);
    _permissionStatus = [](QLocationPermission::Accuracy accuracy) {
#if defined(Q_OS_WIN)
        // Qt reports location as granted on Windows, where starting its source without access would block this thread.
        if (windowsLocationDenied()) {
            return Qt::PermissionStatus::Denied;
        }
#endif
        QLocationPermission permission;
        permission.setAccuracy(accuracy);
        return QCoreApplication::instance()->checkPermission(permission);
    };
}

PositionManager::~PositionManager()
{
    qCDebug(PositionManagerLog) << "Position manager shutdown:" << this;
    blockSignals(true);
    // Stop the borrowed backend and drop the receiver binding while the manager is still whole.
    _releaseDevice();
    for (const ReceiverBinding& binding : _receivers) {
        if (binding.health) {
            binding.health->disconnect(this);
        }
    }
}

void PositionManager::setConfiguration(const Configuration& configuration)
{
    const SourceMode mode = configuration.sourceMode;
    if (_shutdown || _configuration == configuration || (mode != SourceMode::Automatic && mode != SourceMode::ReceiverOnly && mode != SourceMode::InternalOnly) ||
        (configuration.receiver != Receiver::Rtk && configuration.receiver != Receiver::Position)) {
        return;
    }
    const Configuration previous = std::exchange(_configuration, configuration);
    const SourceMode previousMode = previous.sourceMode;
    if (mode == previousMode && configuration.receiver == previous.receiver) {
        // Only the heading offset changed, which needs no new position.
        _updateHeading();
        _emitChanges();
        return;
    }
    if (mode == SourceMode::InternalOnly && previousMode == mode) {
        // Remember the receiver for a later mode change without dropping a stationary device's only fix.
        return;
    }
    if (mode == SourceMode::InternalOnly || previous.receiver != configuration.receiver) {
        _forgetLastKnownPosition(SelectedSource::Receiver);
    }
    if (mode == SourceMode::ReceiverOnly) {
        _forgetLastKnownPosition(SelectedSource::Internal);
    }
    _receiverUsableSinceMs.reset();
    _recoveryTask.cancel();
    _reselect = true;
    _update();
    _setDeviceActive(mode != SourceMode::ReceiverOnly);
}

void PositionManager::setPlatformSourceFactory(SourceFactory factory)
{
    _platformSourceFactory = std::move(factory);
}

void PositionManager::init()
{
    if (_shutdown) {
        return;
    }
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            _recheckDeviceAccess();
        }
    });
    _checkPermission();
}

void PositionManager::shutdown()
{
    if (std::exchange(_shutdown, true)) {
        return;
    }
    qCDebug(PositionManagerLog) << "Releasing position sources";
    _setLastKnownPosition({}, SelectedSource::None);
    setInternalPositionSource(nullptr, SourceStatus::NoSource);
}

void PositionManager::_setupPositionSources()
{
    auto* platformSource = _platformSourceFactory ? _platformSourceFactory(this) : nullptr;
    const bool custom = platformSource != nullptr;
    if (!custom) {
        // Android reports MSL altitude only when asked; platformAltitudeDatum() relies on ellipsoid height.
        platformSource = QGeoPositionInfoSource::createDefaultSource({{QStringLiteral("useMslAltitude"), false}}, this);
        if (platformSource) {
            qCDebug(PositionManagerLog) << "Device position backend:" << platformSource->sourceName();
            // Only from the same backend: Qt's default one can be its NMEA plugin, which opens serial ports.
            _deviceSatellites->setSource(QGeoSatelliteInfoSource::createSource(platformSource->sourceName(), this));
        }
    }
    setInternalPositionSource(
        platformSource, platformSource ? SourceStatus::WaitingForFix : SourceStatus::BackendUnavailable, custom, custom ? GPSAltitudeDatum::Unknown : platformAltitudeDatum());
}

void PositionManager::_handlePermissionStatus(Qt::PermissionStatus permissionStatus)
{
    if (_shutdown) {
        return;
    }
    if (permissionStatus == Qt::PermissionStatus::Granted) {
        if (_device) {
            _restartDevice();
        } else {
            _setupPositionSources();
        }
    } else {
        const bool approximate = _permissionStatus(QLocationPermission::Approximate) == Qt::PermissionStatus::Granted;
        _setInternalPositionStatus(approximate ? SourceStatus::PreciseLocationDenied : SourceStatus::PermissionDenied);
    }
}

void PositionManager::_recheckDeviceAccess()
{
    const bool denied = _platformStatus == SourceStatus::PermissionDenied || _platformStatus == SourceStatus::PreciseLocationDenied;
#if defined(Q_OS_ANDROID)
    // Android's source resumes by itself, and restarting it while location is still off would end that.
    constexpr bool failed = false;
#else
    // Qt's Windows source stops for good when location is switched off.
    const bool failed = _device && _platformStatus == SourceStatus::BackendUnavailable;
#endif
    if (!_shutdown && (denied || failed)) {
        _checkPermission();
    }
}

void PositionManager::_restartDevice()
{
    _setDeviceActive(false);
    _platformStatus = SourceStatus::WaitingForFix;
    _setDeviceActive(_configuration.sourceMode != SourceMode::ReceiverOnly);
    _update();
}

void PositionManager::_checkPermission()
{
    const auto status = _permissionStatus(QLocationPermission::Precise);
    if (status == Qt::PermissionStatus::Undetermined) {
        _setInternalPositionStatus(SourceStatus::PermissionRequired);
        QLocationPermission locationPermission;
        locationPermission.setAccuracy(QLocationPermission::Precise);
        QCoreApplication::instance()->requestPermission(locationPermission, this, [this](const QPermission& permission) { _handlePermissionStatus(permission.status()); });
    } else {
        _handlePermissionStatus(status);
    }
}

void PositionManager::setInternalPositionSource(QGeoPositionInfoSource* source, SourceStatus status, bool custom, GPSAltitudeDatum altitudeDatum)
{
    _usingPluginSource = custom;
    _deviceAltitudeDatum = altitudeDatum;
    _platformStatus = status;
    if (source == _device) {
        _update();
        return;
    }
    _releaseDevice();
    _device = source;
    if (source) {
        connect(source, &QGeoPositionInfoSource::positionUpdated, this, &PositionManager::_devicePositionUpdated);
        connect(source, &QGeoPositionInfoSource::errorOccurred, this, &PositionManager::_deviceErrorOccurred);
        connect(source, &QObject::destroyed, this, [this]() {
            _releaseDevice();
            _bindingChanged(SelectedSource::Internal);
        });
    }
    _bindingChanged(SelectedSource::Internal);
    _setDeviceActive(_configuration.sourceMode != SourceMode::ReceiverOnly);
}

void PositionManager::_setInternalPositionStatus(SourceStatus status)
{
    _platformStatus = status;
    _update();
}

std::unique_ptr<GPSPositionSourceHandle> PositionManager::registerReceiver(GPSSourceHealth* producer, quint64 sessionId, Receiver receiver)
{
    if (!producer || (receiver != Receiver::Rtk && receiver != Receiver::Position)) {
        return nullptr;
    }
    const quint64 token = _setReceiver(receiver, producer, sessionId);
    return std::unique_ptr<GPSPositionSourceHandle>(new GPSPositionSourceHandle(this, receiver, token));
}

quint64 PositionManager::_setReceiver(Receiver receiver, GPSSourceHealth* producer, quint64 sessionId)
{
    ReceiverBinding& binding = _binding(receiver);
    if (binding.health) {
        binding.health->disconnect(this);
    }
    binding.health = producer;
    binding.session = sessionId;
    const quint64 token = ++binding.token;
    if (producer) {
        connect(producer, &GPSSourceHealth::positionChanged, this, [this, receiver]() {
            if (receiver == _configuration.receiver) {
                _update(SelectedSource::Receiver);
            }
        });
        connect(producer, &GPSSourceHealth::satellitesChanged, this, &PositionManager::_emitChanges);
        connect(producer, &QObject::destroyed, this, [this, receiver]() { _setReceiver(receiver, nullptr, 0); });
    }
    if (receiver == _configuration.receiver) {
        _bindingChanged(SelectedSource::Receiver);
    }
    return token;
}

void PositionManager::_retireReceiver(Receiver receiver, quint64 token)
{
    if (token == _binding(receiver).token) {
        _setReceiver(receiver, nullptr, 0);
    }
}

void PositionManager::_releaseDevice()
{
    _setDeviceActive(false);
    if (_device) {
        _device->disconnect(this);
    }
    _device = nullptr;
    _forgetLastKnownPosition(SelectedSource::Internal);
}

void PositionManager::_setLastKnownPosition(const QGeoCoordinate& position, SelectedSource source)
{
    _lastKnownExpiryTask.cancel();
    _lastKnownPosition = position;
    _lastKnownSource = source;
}

void PositionManager::_forgetLastKnownPosition(SelectedSource source)
{
    if (_lastKnownSource == source) {
        _setLastKnownPosition({}, SelectedSource::None);
    }
}

void PositionManager::_setDeviceActive(bool active)
{
    active = active && _device;
    if (_deviceActive == active) {
        return;
    }
    _deviceActive = active;
    if (active) {
        _positionBeforeStart = _device->lastKnownPosition();
        if (!_lastKnownPosition.isValid() && _positionBeforeStart.isValid()) {
            const auto age = std::chrono::milliseconds(_positionBeforeStart.timestamp().msecsTo(QDateTime::currentDateTimeUtc()));
            const auto remaining = std::min<std::chrono::milliseconds>(LAST_KNOWN_POSITION_MAXIMUM_AGE - age, LAST_KNOWN_POSITION_MAXIMUM_AGE);
            if (remaining > std::chrono::milliseconds::zero()) {
                const QGeoCoordinate remembered = _positionBeforeStart.coordinate();
                _setLastKnownPosition(QGeoCoordinate(remembered.latitude(), remembered.longitude()), SelectedSource::Internal);
                _lastKnownExpiryTask.schedule(remaining, [this]() {
                    _forgetLastKnownPosition(SelectedSource::Internal);
                    _update();
                });
            }
        }
        _device->setPreferredPositioningMethods(QGeoPositionInfoSource::SatellitePositioningMethods);
#if !defined(Q_OS_DARWIN)
        _device->setUpdateInterval(_device->minimumUpdateInterval());
#endif
        _device->startUpdates();
        _deviceSatellites->setActive(true);
        _update();
        return;
    }
    if (_device) {
        _device->stopUpdates();
    }
    // Reactivation must not publish a fix from before the stop. An inactive device is never consulted, so this
    // reset needs no re-evaluation, and it must not notify while the service is being destroyed.
    const QSignalBlocker silent(_deviceHealth);
    _deviceSatellites->setActive(false);
    _deviceHealth->reset();
}

void PositionManager::_devicePositionUpdated(const QGeoPositionInfo& position)
{
    // A stopped backend may still deliver a report it queued before stopUpdates().
    if (!_deviceActive) {
        return;
    }
    // GeoClue starts by resending the position it already had, which is not a new fix.
    const QGeoPositionInfo beforeStart = std::exchange(_positionBeforeStart, {});
    if (beforeStart.isValid() && position == beforeStart) {
        return;
    }
    _platformStatus = SourceStatus::WaitingForFix;
    if (_selectedKind == SelectedSource::Internal) {
        _setPositioningError(QGeoPositionInfoSource::NoError);
    }
    GPSObservation observation;
    observation.position = position;
    observation.monotonicTimestampUs = _scheduler->nowUs();
    // An altitude without a vertical accuracy may be a placeholder, such as Core Location's for a 2D fix.
    if (position.hasAttribute(QGeoPositionInfo::VerticalAccuracy) && qIsFinite(position.coordinate().altitude())) {
        observation.altitudeDatum = _deviceAltitudeDatum;
        // The platform does not say how it found the position. Only satellites tell a fix from a network estimate.
        const int used = _deviceHealth->satellites().used.value_or(0);
        if (used >= GPSSatelliteSummary::SATELLITES_FOR_FIX) {
            observation.fixQuality = GPSObservation::FixQuality::Fix3D;
            observation.satellitesUsed = used;
        }
    }
    _deviceHealth->updateObservation(observation);
}

void PositionManager::_deviceErrorOccurred(QGeoPositionInfoSource::Error error)
{
    if (!_deviceActive) {
        return;
    }
    if (error == QGeoPositionInfoSource::AccessError) {
        _platformStatus = SourceStatus::PermissionDenied;
    } else if (error == QGeoPositionInfoSource::ClosedError || error == QGeoPositionInfoSource::UnknownSourceError) {
        _platformStatus = SourceStatus::BackendUnavailable;
    }
    if (_selectedKind == SelectedSource::Internal) {
        _setPositioningError(error);
    }
    // A timeout means no new fix, which freshness already expires; only real failures invalidate the fix.
    if (error != QGeoPositionInfoSource::NoError && error != QGeoPositionInfoSource::UpdateTimeoutError) {
        _forgetLastKnownPosition(SelectedSource::Internal);
        _deviceHealth->invalidatePosition();
    }
    _update();
}

void PositionManager::_bindingChanged(SelectedSource kind)
{
    // A rebound role needs a fresh selection even when its health object is unchanged.
    _reselect = _reselect || _selectedKind == kind;
    _update();
}

void PositionManager::_update(SelectedSource reporter)
{
    const SelectedSource chosen = _choose();
    GPSSourceHealth* const health = _sourceHealth(chosen);
    bool republish = reporter == chosen;
    if (_reselect || chosen != _selectedKind || _currentHealth != health) {
        qCDebug(PositionManagerLog) << "Ground-station position source changed"
                                    << "source:" << chosen << "selected:" << health;
        _reselect = false;
        _selectedKind = chosen;
        _currentHealth = health;
        _selectionRevision = health ? health->observationRevision() : 0;
        _authorized = false;
        _published = {};
        _gcsPositioningError = QGeoPositionInfoSource::NoError;
        republish = _configuration.sourceMode == SourceMode::Automatic;
    }
    // Standby deadlines can run before the selected source's deadline.
    if (republish || (_published.position.isValid() && !_accepted(_selectedKind))) {
        _republish();
    }
    _updateStatus();
    // A stationary device can go silent after its first fix, and a receiver can be unplugged. Only the marker may outlive
    // the fix.
    if (_published.position.isValid()) {
        _setLastKnownPosition(_published.position, _selectedKind);
    }
    _published.markerPosition = _lastKnownPosition;
    _updateHeading();
    const bool reported = republish && _published.position.isValid();
    _emitChanges();
    if (reported) {
        emit gcsPositionReported();
    }
}

void PositionManager::setCompassReading(qreal heading, const MagneticFieldStrength& field)
{
    if (_shutdown) {
        return;
    }
    _compassHeading = heading;
    _compassField = field;
    _updateHeading();
    _emitChanges();
}

void PositionManager::_updateHeading()
{
    _setHeading(qQNaN(), HeadingSource::None);
    if (qIsFinite(_published.antennaHeading)) {
        _setHeading(std::fmod(_published.antennaHeading + _configuration.headingOffsetDegrees + 360., 360.), HeadingSource::Antennas);
        return;
    }
    if (qIsFinite(_published.course)) {
        _setHeading(_published.course, HeadingSource::Course);
        return;
    }
    if (!qIsFinite(_compassHeading)) {
        return;
    }
    const auto earth = geomagneticField(_published.markerPosition, QDateTime::currentDateTimeUtc());
    if (earth && earth->matches(_compassField)) {
        _setHeading(std::fmod(_compassHeading + earth->declination + 360., 360.), HeadingSource::Compass);
    }
}

void PositionManager::_setHeading(qreal heading, HeadingSource source)
{
    _published.heading = heading;
    _published.headingSource = source;
}

PositionManager::SelectedSource PositionManager::_choose()
{
    if (_configuration.sourceMode == SourceMode::ReceiverOnly) {
        return SelectedSource::Receiver;
    }
    if (_configuration.sourceMode == SourceMode::InternalOnly) {
        return SelectedSource::Internal;
    }
    const bool receiverUsable = _accepted(SelectedSource::Receiver).has_value();
    const bool deviceUsable = _accepted(SelectedSource::Internal).has_value();
    // A receiver that recovers while the device works takes over only after staying usable for RECOVERY_DELAY.
    if (receiverUsable && deviceUsable && _selectedKind == SelectedSource::Internal) {
        const qint64 nowMs = _scheduler->nowMs();
        if (!_receiverUsableSinceMs) {
            _receiverUsableSinceMs = nowMs;
        }
        const auto remaining = RECOVERY_DELAY - std::chrono::milliseconds(nowMs - *_receiverUsableSinceMs);
        if (remaining > std::chrono::milliseconds::zero()) {
            _recoveryTask.schedule(remaining, [this]() { _update(); });
            return SelectedSource::Internal;
        }
    }
    _receiverUsableSinceMs.reset();
    _recoveryTask.cancel();
    if (receiverUsable) {
        return SelectedSource::Receiver;
    }
    if (deviceUsable) {
        return SelectedSource::Internal;
    }
    if (_sourceHealth(_selectedKind)) {
        return _selectedKind;
    }
    return _sourceHealth(SelectedSource::Receiver) ? SelectedSource::Receiver : SelectedSource::Internal;
}

void PositionManager::_republish()
{
    _published = {};
    if (!_currentHealth) {
        return;
    }
    // Pinned selections need a new observation, not a timeout change.
    _authorized = _configuration.sourceMode == SourceMode::Automatic || _currentHealth->observationRevision() != _selectionRevision;
    const auto accepted = acceptedObservation();
    if (!accepted) {
        if (_currentHealth->state() != GPSSourceHealth::State::NoData && _gcsPositioningError == QGeoPositionInfoSource::NoError) {
            _setPositioningError(QGeoPositionInfoSource::UpdateTimeoutError);
        }
        return;
    }
    _setPositioningError(QGeoPositionInfoSource::NoError);
    _published = {.position = accepted->position.coordinate(),
                  .course = accepted->heading(),
                  .antennaHeading = accepted->antennaHeadingDegrees.value_or(qQNaN()),
                  .horizontalAccuracy = accepted->position.attribute(QGeoPositionInfo::HorizontalAccuracy)};
}

void PositionManager::_updateStatus()
{
    _selectedSource = _currentHealth ? _selectedKind : SelectedSource::None;
    SourceStatus status = SourceStatus::NoSource;
    if (_currentHealth) {
        switch (_currentHealth->state()) {
        case GPSSourceHealth::State::NoData:
            status = SourceStatus::WaitingForFix;
            break;
        case GPSSourceHealth::State::Usable:
            // clang-format off
            status = !_accepted(_selectedKind)       ? SourceStatus::Stale
                     : _published.position.isValid() ? SourceStatus::Active
                                                     : SourceStatus::WaitingForFix;
            // clang-format on
            break;
        case GPSSourceHealth::State::Stale:
            status = SourceStatus::Stale;
            break;
        case GPSSourceHealth::State::Invalid:
            status = _currentHealth->positionHeld() ? SourceStatus::HeldPosition : SourceStatus::InvalidFix;
            break;
        }
    } else if (_configuration.sourceMode != SourceMode::ReceiverOnly) {
        status = _platformStatus;
    }
    if (_selectedSource == SelectedSource::Internal &&
        (_platformStatus == SourceStatus::PermissionDenied || _platformStatus == SourceStatus::PreciseLocationDenied || _platformStatus == SourceStatus::BackendUnavailable)) {
        status = _platformStatus;
    }
    _sourceStatus = status;
}

void PositionManager::_emitChanges()
{
    // Each notified value is recorded before its signal, so a nested update never repeats an older value.
    const Notified::Selection selection{_selectedSource, _sourceStatus, selectedSourceName(), sourceStatusText()};
    if (std::exchange(_notified.selection, selection) != selection) {
        emit selectionChanged();
    }
    const QString satellites = satellitesText();
    if (std::exchange(_notified.satellitesText, satellites) != satellites) {
        emit satellitesTextChanged();
    }
    const qreal accuracy = _published.horizontalAccuracy;
    if (std::exchange(_notified.publication.horizontalAccuracy, accuracy) != accuracy) {
        emit gcsPositionHorizontalAccuracyChanged(accuracy);
    }
    const qreal heading = _published.heading;
    const qreal notifiedHeading = std::exchange(_notified.publication.heading, heading);
    const HeadingSource headingSource = _published.headingSource;
    const bool headingSourceChanged = std::exchange(_notified.publication.headingSource, headingSource) != headingSource;
    if (headingSourceChanged || (notifiedHeading != heading && !(qIsNaN(notifiedHeading) && qIsNaN(heading)))) {
        emit gcsHeadingChanged(heading);
    }
    const QGeoCoordinate position = _published.position;
    if (std::exchange(_notified.publication.position, position) != position) {
        emit gcsPositionChanged(position);
    }
    const QGeoCoordinate markerPosition = _published.markerPosition;
    if (std::exchange(_notified.publication.markerPosition, markerPosition) != markerPosition) {
        emit gcsMarkerPositionChanged(markerPosition);
    }
}

void PositionManager::_setPositioningError(QGeoPositionInfoSource::Error error)
{
    if (_gcsPositioningError == error) {
        return;
    }
    _gcsPositioningError = error;
    if (error != QGeoPositionInfoSource::NoError) {
        qCDebug(PositionManagerLog) << "Positioning error:" << error;
    }
}

std::optional<GPSObservation> PositionManager::acceptedObservation(GPSObservation::PositionUse use, std::optional<std::chrono::milliseconds> maximumAge) const
{
    return _currentHealth && _authorized ? _accepted(_selectedKind, use, maximumAge) : std::nullopt;
}

std::optional<GPSObservation> PositionManager::_accepted(SelectedSource kind, GPSObservation::PositionUse use, std::optional<std::chrono::milliseconds> maximumAge) const
{
    const GPSSourceHealth* const health = _sourceHealth(kind);
    auto observation = health ? health->acceptedObservation(use, maximumAge) : std::nullopt;
    if (observation && kind == SelectedSource::Receiver && _receiverSource().session != 0 && observation->sessionId != _receiverSource().session) {
        return std::nullopt;
    }
    return observation;
}

GPSSourceHealth* PositionManager::_sourceHealth(SelectedSource kind) const
{
    switch (kind) {
    case SelectedSource::Receiver:
        return _receiverSource().health.data();
    case SelectedSource::Internal:
        return _device ? _deviceHealth : nullptr;
    case SelectedSource::None:
        break;
    }
    return nullptr;
}

QString PositionManager::selectedSourceName() const
{
    switch (_selectedSource) {
    case SelectedSource::None:
        return tr("None");
    case SelectedSource::Receiver:
        return _configuration.receiver == Receiver::Position ? tr("Position receiver") : tr("GNSS receiver");
    case SelectedSource::Internal:
        return _usingPluginSource ? tr("Plugin positioning") : tr("Internal positioning");
    }
    return {};
}

bool PositionManager::_receiverHoldsPosition() const
{
    const GPSSourceHealth* const receiver = _sourceHealth(SelectedSource::Receiver);
    return receiver && receiver->positionHeld();
}

bool PositionManager::_usingDeviceFallback() const
{
    return _configuration.sourceMode == SourceMode::Automatic && _configuration.receiver == Receiver::Position && _selectedSource == SelectedSource::Internal &&
        _sourceStatus == SourceStatus::Active;
}

QString PositionManager::satellitesText() const
{
    return _currentHealth ? _currentHealth->satellites().text() : QString();
}

QString PositionManager::sourceStatusText() const
{
    switch (_sourceStatus) {
    case SourceStatus::NoSource:
        return tr("Selected position source is not connected");
    case SourceStatus::PermissionRequired:
        return tr("Waiting for location permission");
    case SourceStatus::PermissionDenied:
        return tr("Location permission denied");
    case SourceStatus::PreciseLocationDenied:
        return tr("Location permission is approximate; allow precise location");
    case SourceStatus::BackendUnavailable:
        return tr("This device's location service is off or unavailable");
    case SourceStatus::WaitingForFix:
        return tr("Waiting for a position fix");
    case SourceStatus::Active:
        if (_usingDeviceFallback()) {
            return _receiverHoldsPosition()
                ? tr("Using this device because the position receiver is still set up as a base")
                : tr("Using this device until the position receiver has a stable fix");
        }
        return tr("Position is usable");
    case SourceStatus::Stale:
        return tr("Position data is stale");
    case SourceStatus::InvalidFix:
        return tr("Position fix does not meet accuracy requirements");
    case SourceStatus::HeldPosition:
        return tr("The receiver is still set up as a base, so its position stays the same when it moves");
    }
    return {};
}
