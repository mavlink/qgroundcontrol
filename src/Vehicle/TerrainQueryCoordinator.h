#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtPositioning/QGeoCoordinate>

#include "TerrainRequest.h"

class Vehicle;

/// \brief Coordinates the terrain-query workflows attached to a Vehicle:
///
///   1. Manual home: resolve and validate the terrain altitude at the selected coordinate.
///   2. Altitude-above-terrain polling: on Vehicle coordinate updates, query terrain
///      and update the vehicle's altitudeAboveTerr fact, throttled by time/distance.
///
/// Each workflow owns a single outstanding TerrainRequest; starting a new request
/// while one is in flight cancels the previous one.
///
class TerrainQueryCoordinator : public QObject
{
    Q_OBJECT

public:
    explicit TerrainQueryCoordinator(Vehicle* vehicle);

    void requestHomeAltitude(const QGeoCoordinate& coord);
    bool homeAltitudePending() const { return _homeRequest.isActive(); }
    void cancelHomeAltitude() { _homeRequest.cancel(); }

    /// Periodic altitude-above-terrain query. Connected to Vehicle::coordinateChanged.
    /// Throttled by time (500 ms min) and distance/altitude deltas (2 m / 0.5 m).
    void updateAltAboveTerrain();

signals:
    void homeAltitudeReady(const QGeoCoordinate& coord, double altitudeAMSL);

private:
    void _altitudeAboveTerrainReceived(const TerrainHeights& result);

    Vehicle* _vehicle = nullptr;

    TerrainRequest _homeRequest;

    QElapsedTimer _altQueryTimer;
    TerrainRequest _altRequest;
    QGeoCoordinate _altLastCoord;
    float _altLastRelAlt = qQNaN();
};
