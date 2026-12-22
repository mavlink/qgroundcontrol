#pragma once

#include <QtCore/QList>
#include <QtPositioning/QGeoCoordinate>

/// @file
/// @brief Standard test coordinates and shapes

namespace TestFixtures {
namespace Coord {

/// Origin coordinate (0, 0, 0)
inline QGeoCoordinate origin()
{
    return QGeoCoordinate(0.0, 0.0, 0.0);
}

/// Zurich, Switzerland - standard test location with reasonable values
inline QGeoCoordinate zurich()
{
    return QGeoCoordinate(47.3977, 8.5456, 408.0);
}

/// Seattle area - used by many mission manager tests
inline QGeoCoordinate seattle()
{
    return QGeoCoordinate(47.6335, -122.0890, 122.0);
}

/// Common origin used by mission manager transect tests (Survey, Corridor, StructureScan)
/// Seattle area, no altitude (2D)
inline QGeoCoordinate missionTestOrigin()
{
    return QGeoCoordinate(47.633550640000003, -122.08982199);
}

/// Axis-aligned rectangle used by QGCMapPolygon and QGCMapPolyline tests
/// Seattle area, no altitude (2D)
QList<QGeoCoordinate> missionTestRectangle();

/// Generate a path of waypoints from start coordinate
/// @param start Starting coordinate
/// @param count Number of waypoints
/// @param spacingMeters Distance between waypoints
/// @param heading Direction of path in degrees
/// @return List of waypoint coordinates
QList<QGeoCoordinate> waypointPath(const QGeoCoordinate& start, int count, double spacingMeters = 100.0, double heading = 0.0);

}  // namespace Coord
}  // namespace TestFixtures
