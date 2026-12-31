#include <QtCore/QCoreApplication>
#include <QtCore/QJsonObject>

#include "QGCMapCircle.h"
#include "QGCQGeoCoordinate.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QGCQGeoCoordinate center(QGeoCoordinate(47.0, 8.0));
    QGCMapCircle circle(center.coordinate(), 32.5);
    if (circle.showRotation() || !circle.clockwiseRotation() || circle.radius()->rawUnits() != QStringLiteral("m")) {
        return 1;
    }

    (void) QObject::connect(&center, &QGCQGeoCoordinate::coordinateChanged, &circle, &QGCMapCircle::setCenter);
    center.setCoordinate(QGeoCoordinate(47.5, 8.5));
    if (!center.dirty() || !circle.dirty()) {
        return 2;
    }

    QJsonObject json;
    circle.saveToJson(json);
    QGCMapCircle restored;
    QString error;
    return restored.loadFromJson(json, error) && restored.center() == center.coordinate() && restored.radius()->rawValue().toDouble() == 32.5 ? 0 : 3;
}
