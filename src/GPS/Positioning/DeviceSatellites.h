#pragma once

#include <chrono>

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtPositioning/QGeoSatelliteInfoSource>

#include "GPSSatelliteSummary.h"
#include "ScheduledTask.h"

class GPSSourceHealth;

/// Reports the satellites this device receives to the health of its position. Of the platforms QGC supports, only
/// Android provides them.
class DeviceSatellites : public QObject
{
    Q_OBJECT

public:
    DeviceSatellites(GPSSourceHealth* health, RuntimeScheduler* scheduler, QObject* parent = nullptr);
    ~DeviceSatellites() override;

    /// Borrows @a source, which runs while active. Null without one.
    void setSource(QGeoSatelliteInfoSource* source);
    void setActive(bool active);

    /// Reports come once a second, so this outlasts a few late or missing ones.
    static constexpr std::chrono::milliseconds REPORT_TIMEOUT{5000};

private:
    void _satellitesInViewUpdated(const QList<QGeoSatelliteInfo>& satellites);
    void _satellitesInUseUpdated(const QList<QGeoSatelliteInfo>& satellites);
    void _clear();

    static constexpr int UPDATE_INTERVAL_MS = 1000;

    GPSSourceHealth* const _health;
    ScheduledTask _expiryTask;
    QPointer<QGeoSatelliteInfoSource> _source;
    bool _active = false;
    GPSSatelliteSummary _summary;
};
