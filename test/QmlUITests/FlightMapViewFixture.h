#pragma once

#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtPositioning/QGeoCoordinate>

#include "QGroundControlQmlGlobal.h"

namespace TestFixtures {

/// Engine startup loads the persisted position into a cache shared by subsequent views.
[[nodiscard]] inline auto saveFlightMapView(const QGeoCoordinate& center, double zoom)
{
    const QGeoCoordinate previousPosition = QGroundControlQmlGlobal::flightMapPosition();
    const double previousZoom = QGroundControlQmlGlobal::flightMapZoom();
    const QString group = QStringLiteral("FlightMapPosition");
    const QVariantMap values = {
        {QStringLiteral("Latitude"), center.latitude()},
        {QStringLiteral("Longitude"), center.longitude()},
        {QStringLiteral("FlightMapZoom"), zoom},
    };
    QSettings settings;
    settings.beginGroup(group);
    QVariantMap previous;
    for (const auto& [key, value] : values.asKeyValueRange()) {
        previous.insert(key, settings.value(key));
        settings.setValue(key, value);
    }
    return qScopeGuard([group, previous, previousPosition, previousZoom] {
        QGroundControlQmlGlobal::setFlightMapViewForTest(previousPosition, previousZoom);
        QSettings restored;
        restored.beginGroup(group);
        for (const auto& [key, value] : previous.asKeyValueRange()) {
            if (value.isValid()) {
                restored.setValue(key, value);
            } else {
                restored.remove(key);
            }
        }
    });
}

}  // namespace TestFixtures
