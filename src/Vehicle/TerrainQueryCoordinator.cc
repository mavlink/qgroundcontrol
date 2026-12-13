#include "TerrainQueryCoordinator.h"

#include <cmath>

#include "AppMessages.h"
#include "QGCLoggingCategory.h"
#include "TerrainElevation.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(TerrainQueryCoordinatorLog, "Vehicle.TerrainQueryCoordinator")

namespace {

// DO_SET_HOME sanity bounds for resolved terrain altitude (AMSL, meters).
constexpr double kSetHomeTerrainAltMax = 10000.0;
constexpr double kSetHomeTerrainAltMin = -500.0;

// Altitude-above-terrain polling throttle.
constexpr int kAltQueryMinIntervalMs = 500;
constexpr qreal kAltMinDistanceTraveled = 2.0;  // meters
constexpr float kAltMinAltitudeChanged = 0.5f;  // meters

}  // namespace

TerrainQueryCoordinator::TerrainQueryCoordinator(Vehicle* vehicle)
    : QObject(vehicle)
    , _vehicle(vehicle)
{
    _altQueryTimer.restart();
}

void TerrainQueryCoordinator::requestHomeAltitude(const QGeoCoordinate& coord)
{
    _homeRequest = TerrainElevation::instance()->requestHeights({coord}, this, [this, coord](const TerrainHeights& result) {
        if (!result.ok()) {
            QGC::showAppMessage(tr("Set Home failed, terrain data not available for selected coordinate"));
            return;
        }
        const double terrainAltitude = result.heights.first();
        if (terrainAltitude <= kSetHomeTerrainAltMax && terrainAltitude >= kSetHomeTerrainAltMin) {
            emit homeAltitudeReady(coord, terrainAltitude);
        } else {
            qCDebug(TerrainQueryCoordinatorLog) << "Home elevation out of limits";
        }
    });
}

void TerrainQueryCoordinator::updateAltAboveTerrain()
{
    // Throttle: no query sooner than 500 ms after the last one. Any requests that miss
    // this window are fine — the next coordinateChanged will re-trigger us.
    if (_altQueryTimer.elapsed() < kAltQueryMinIntervalMs) {
        return;
    }

    const QGeoCoordinate currentCoord = _vehicle->coordinate();
    if (!currentCoord.isValid()) {
        return;
    }

    // Throttle: require minimum distance/altitude deltas to avoid pounding the
    // terrain service with near-identical queries.
    const float currentRelAlt = _vehicle->altitudeRelative()->rawValue().toFloat();
    if (_altLastCoord.isValid() && !qIsNaN(_altLastRelAlt)) {
        if (_altLastCoord.distanceTo(currentCoord) < kAltMinDistanceTraveled && std::fabs(currentRelAlt - _altLastRelAlt) < kAltMinAltitudeChanged) {
            return;
        }
    }

    _altLastCoord = currentCoord;
    _altLastRelAlt = currentRelAlt;

    _altRequest = TerrainElevation::instance()->requestHeights({currentCoord}, this, [this](const TerrainHeights& result) { _altitudeAboveTerrainReceived(result); });
    _altQueryTimer.restart();
}

void TerrainQueryCoordinator::_altitudeAboveTerrainReceived(const TerrainHeights& result)
{
    if (!result.ok()) {
        qCDebug(TerrainQueryCoordinatorLog) << "_altitudeAboveTerrainReceived: terrain data not available";
    } else {
        const double terrainAltitude = result.heights.first();
        const double altitudeAboveTerrain = _vehicle->altitudeAMSL()->rawValue().toDouble() - terrainAltitude;
        _vehicle->altitudeAboveTerr()->setRawValue(altitudeAboveTerrain);
    }
}
