#include "FollowMe.h"

#include <QtCore/QApplicationStatic>
#include <QtPositioning/QGeoPositionInfo>

#include "AppSettings.h"
#include "FirmwarePlugin.h"
#include "GPSManager.h"
#include "GPSProtocolMath.h"
#include "MonotonicClock.h"
#include "MultiVehicleManager.h"
#include "PositionManager.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(FollowMeLog, "API.FollowMe")

Q_APPLICATION_STATIC(FollowMe, _followMeInstance);

FollowMe::FollowMe(QObject* parent)
    : QObject(parent)
{
    // qCDebug(FollowMeLog) << Q_FUNC_INFO << this;
}

FollowMe::~FollowMe()
{
    // qCDebug(FollowMeLog) << Q_FUNC_INFO << this;
}

FollowMe* FollowMe::instance()
{
    return _followMeInstance();
}

void FollowMe::init()
{
    static bool once = false;
    if (!once) {
        (void) connect(GPSManager::instance()->positionManager(), &PositionManager::gcsPositionReported, this, &FollowMe::_gcsPositionReported);
        (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::vehicleAdded, this, &FollowMe::_vehicleAdded);
        (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::vehicleRemoved, this, &FollowMe::_vehicleRemoved);
        (void) connect(SettingsManager::instance()->appSettings()->followTarget(), &Fact::rawValueChanged, this, &FollowMe::_settingsChanged);

        _settingsChanged(SettingsManager::instance()->appSettings()->followTarget()->rawValue());
    }
    once = true;
}

void FollowMe::_settingsChanged(QVariant value)
{
    _currentMode = static_cast<FollowMode>(value.toUInt());

    switch (_currentMode) {
    case MODE_NEVER:
        _disableFollowSend();
        break;
    case MODE_ALWAYS:
        _enableFollowSend();
        break;
    case MODE_FOLLOWME:
        _enableIfVehicleInFollow();
        break;
    }
}

void FollowMe::_enableFollowSend()
{
    _sending = true;
}

void FollowMe::_disableFollowSend()
{
    _sending = false;
    _lastReportedUs = 0;
    _lastHeading = qQNaN();
}

void FollowMe::_gcsPositionReported()
{
    if (!_sending) {
        return;
    }
    const auto observation = GPSManager::instance()->positionManager()->acceptedObservation(GPSObservation::PositionUse::Motion);
    // Vehicles predict the target's motion from the time a report arrives. Sending a fix again would make its position look new.
    if (!observation || MonotonicClock::fresh(_lastReportedUs, observation->monotonicTimestampUs, MINIMUM_REPORT_INTERVAL)) {
        return;
    }
    _lastReportedUs = observation->monotonicTimestampUs;
    _sendGCSMotionReport();
}

void FollowMe::_sendGCSMotionReport()
{
    const PositionManager* const positionManager = GPSManager::instance()->positionManager();
    const auto observation = positionManager->acceptedObservation(GPSObservation::PositionUse::Motion);
    if (!observation) {
        return;
    }
    const auto& geoPositionInfo = observation->position;
    const QGeoCoordinate gcsCoordinate = geoPositionInfo.coordinate();

    // First check to see if any vehicles need follow me updates
    bool needFollowMe = false;
    if (_currentMode == MODE_ALWAYS) {
        needFollowMe = true;
    } else if (_currentMode == MODE_FOLLOWME) {
        QmlObjectListModel* const vehicles = MultiVehicleManager::instance()->vehicles();
        for (int i = 0; i < vehicles->count(); i++) {
            const Vehicle* const vehicle = vehicles->value<const Vehicle*>(i);
            if (vehicle && _isFollowFlightMode(vehicle, vehicle->flightMode())) {
                needFollowMe = true;
            }
        }
    }
    if (!needFollowMe) {
        return;
    }

    GCSMotionReport motionReport{};
    uint8_t estimationCapabilities = 0;

    motionReport.lat_int = GPSProtocolMath::degreesToE7(gcsCoordinate.latitude());
    motionReport.lon_int = GPSProtocolMath::degreesToE7(gcsCoordinate.longitude());
    const auto altitudeMsl = observation->altitudeMslMeters();
    estimationCapabilities |= (1 << POS);

    // Two antennas show where the ground station faces, also while it stands still or moves sideways.
    if (positionManager->gcsHeadingSource() == PositionManager::HeadingSource::Antennas) {
        estimationCapabilities |= (1 << HEADING);
        _lastHeading = positionManager->gcsHeading();
    } else if (geoPositionInfo.hasAttribute(QGeoPositionInfo::Direction)) {
        estimationCapabilities |= (1 << HEADING);
        _lastHeading = geoPositionInfo.attribute(QGeoPositionInfo::Direction);
    }
    // A vehicle that keeps its place relative to this heading must not swing around when the ground station stops.
    motionReport.headingDegrees = _lastHeading;

    if (geoPositionInfo.hasAttribute(QGeoPositionInfo::HorizontalAccuracy)) {
        motionReport.pos_std_dev[0] = motionReport.pos_std_dev[1] = geoPositionInfo.attribute(QGeoPositionInfo::HorizontalAccuracy);
    }

    if (altitudeMsl && geoPositionInfo.hasAttribute(QGeoPositionInfo::VerticalAccuracy)) {
        motionReport.pos_std_dev[2] = geoPositionInfo.attribute(QGeoPositionInfo::VerticalAccuracy);
    }

    if (geoPositionInfo.hasAttribute(QGeoPositionInfo::Direction) && geoPositionInfo.hasAttribute(QGeoPositionInfo::GroundSpeed)) {
        estimationCapabilities |= (1 << VEL);

        const qreal direction = qDegreesToRadians(geoPositionInfo.attribute(QGeoPositionInfo::Direction));
        const qreal velocity = geoPositionInfo.attribute(QGeoPositionInfo::GroundSpeed);

        motionReport.vxMetersPerSec = cos(direction) * velocity;
        motionReport.vyMetersPerSec = sin(direction) * velocity;
        if (altitudeMsl) {
            motionReport.vzMetersPerSec = observation->velocityDownMetersPerSecond.value_or(0);
        }
    } else {
        motionReport.vxMetersPerSec = 0;
        motionReport.vyMetersPerSec = 0;
    }

    QmlObjectListModel* const vehicles = MultiVehicleManager::instance()->vehicles();

    for (int i = 0; i < vehicles->count(); i++) {
        Vehicle* const vehicle = vehicles->value<Vehicle*>(i);
        if (vehicle && ((_currentMode == MODE_ALWAYS) || (_isFollowFlightMode(vehicle, vehicle->flightMode())))) {
            motionReport.altMetersAMSL = altitudeMsl.value_or(vehicle->homePosition().altitude());
            qCDebug(FollowMeLog) << "sendGCSMotionReport latInt:lonInt:altMetersAMSL" << motionReport.lat_int << motionReport.lon_int << motionReport.altMetersAMSL;
            vehicle->firmwarePlugin()->sendGCSMotionReport(vehicle, motionReport, estimationCapabilities);
        }
    }
}

void FollowMe::_vehicleAdded(Vehicle* vehicle)
{
    (void) connect(vehicle, &Vehicle::flightModeChanged, this, &FollowMe::_enableIfVehicleInFollow);
    _enableIfVehicleInFollow();
}

void FollowMe::_vehicleRemoved(Vehicle* vehicle)
{
    (void) disconnect(vehicle, &Vehicle::flightModeChanged, this, &FollowMe::_enableIfVehicleInFollow);
    _enableIfVehicleInFollow();
}

void FollowMe::_enableIfVehicleInFollow()
{
    if (_currentMode != MODE_FOLLOWME) {
        return;
    }

    // Any vehicle in follow mode will enable the system
    QmlObjectListModel* const vehicles = MultiVehicleManager::instance()->vehicles();

    for (int i = 0; i < vehicles->count(); i++) {
        const Vehicle* const vehicle = vehicles->value<const Vehicle*>(i);
        if (_isFollowFlightMode(vehicle, vehicle->flightMode())) {
            _enableFollowSend();
            return;
        }
    }

    _disableFollowSend();
}

bool FollowMe::_isFollowFlightMode(const Vehicle* vehicle, const QString& flightMode)
{
    return (flightMode.compare(vehicle->followFlightMode()) == 0);
}
