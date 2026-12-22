#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtPositioning/QGeoSatelliteInfoSource>

#include "GPSSatelliteSummary.h"

class GPSSourceHealth;

/// Reports the satellites this device receives to the health of its position. Of the platforms QGC supports, only
/// Android provides them.
class DeviceSatellites : public QObject
{
    Q_OBJECT

public:
    explicit DeviceSatellites(GPSSourceHealth* health, QObject* parent = nullptr);
    ~DeviceSatellites() override;

    /// Borrows @a source, which runs while active. Null without one.
    void setSource(QGeoSatelliteInfoSource* source);
    void setActive(bool active);

private:
    void _satellitesInViewUpdated(const QList<QGeoSatelliteInfo>& satellites);
    void _satellitesInUseUpdated(const QList<QGeoSatelliteInfo>& satellites);
    void _clear();

    static constexpr int UPDATE_INTERVAL_MS = 1000;

    GPSSourceHealth* const _health;
    QPointer<QGeoSatelliteInfoSource> _source;
    bool _active = false;
    GPSSatelliteSummary _summary;
};
