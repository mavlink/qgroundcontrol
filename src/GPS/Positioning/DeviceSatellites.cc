#include "DeviceSatellites.h"

#include <algorithm>
#include <utility>

#include "GPSSourceHealth.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(DeviceSatellitesLog, "GPS.Positioning.DeviceSatellites")

DeviceSatellites::DeviceSatellites(GPSSourceHealth* health, RuntimeScheduler* scheduler, QObject* parent)
    : QObject(parent)
    , _health(health)
    , _expiryTask(scheduler, this)
{}

DeviceSatellites::~DeviceSatellites()
{
    // The health can already be destroyed.
    if (_source) {
        _source->disconnect(this);
        _source->stopUpdates();
    }
}

void DeviceSatellites::setSource(QGeoSatelliteInfoSource* source)
{
    if (source == _source) {
        return;
    }
    if (_source) {
        _source->disconnect(this);
        _source->stopUpdates();
    }
    _clear();
    _source = source;
    if (!source) {
        return;
    }
    source->setUpdateInterval(UPDATE_INTERVAL_MS);
    connect(source, &QGeoSatelliteInfoSource::satellitesInViewUpdated, this, &DeviceSatellites::_satellitesInViewUpdated);
    connect(source, &QGeoSatelliteInfoSource::satellitesInUseUpdated, this, &DeviceSatellites::_satellitesInUseUpdated);
    connect(source, &QGeoSatelliteInfoSource::errorOccurred, this, [this](QGeoSatelliteInfoSource::Error error) {
        qCDebug(DeviceSatellitesLog) << "Satellite source error:" << error;
        _clear();
    });
    connect(source, &QObject::destroyed, this, &DeviceSatellites::_clear);
    if (_active) {
        source->startUpdates();
    }
}

void DeviceSatellites::setActive(bool active)
{
    if (std::exchange(_active, active) == active || !_source) {
        return;
    }
    if (active) {
        _source->startUpdates();
    } else {
        _source->stopUpdates();
        _clear();
    }
}

void DeviceSatellites::_satellitesInViewUpdated(const QList<QGeoSatelliteInfo>& satellites)
{
    _summary.inView = static_cast<int>(satellites.size());
    _summary.strong =
        static_cast<int>(std::ranges::count_if(satellites, [](const QGeoSatelliteInfo& satellite) { return satellite.signalStrength() >= GPSSatelliteSummary::MINIMUM_SIGNAL; }));
}

void DeviceSatellites::_satellitesInUseUpdated(const QList<QGeoSatelliteInfo>& satellites)
{
    _summary.used = static_cast<int>(satellites.size());
    // Follows the satellites in view. A stopped source may still deliver a report it had queued.
    if (_active) {
        // Device positions can continue as network estimates when satellite reports stop.
        _expiryTask.schedule(REPORT_TIMEOUT, [this]() { _clear(); });
        _health->updateSatellites(_summary);
    }
}

void DeviceSatellites::_clear()
{
    _expiryTask.cancel();
    _summary = {};
    _health->updateSatellites(_summary);
}
