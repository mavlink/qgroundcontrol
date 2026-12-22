#include "CoordFixtures.h"

namespace TestFixtures {
namespace Coord {

QList<QGeoCoordinate> missionTestRectangle()
{
    return {
        QGeoCoordinate(47.635638361473475, -122.09269407980834),
        QGeoCoordinate(47.635638361473475, -122.08545246602667),
        QGeoCoordinate(47.63057923872075, -122.08545246602667),
        QGeoCoordinate(47.63057923872075, -122.09269407980834),
    };
}

QList<QGeoCoordinate> waypointPath(const QGeoCoordinate& start, int count, double spacingMeters, double heading)
{
    QList<QGeoCoordinate> coords;
    coords.reserve(count);

    QGeoCoordinate current = start;
    for (int i = 0; i < count; ++i) {
        coords.append(current);
        current = current.atDistanceAndAzimuth(spacingMeters, heading);
    }

    return coords;
}

}  // namespace Coord
}  // namespace TestFixtures
