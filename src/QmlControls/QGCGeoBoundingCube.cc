#include "QGCGeoBoundingCube.h"

#include <algorithm>
#include <cmath>

#include <QtCore/QDebug>

double QGCGeoBoundingCube::MaxAlt = 1000000.0;
double QGCGeoBoundingCube::MinAlt = -1000000.0;
double QGCGeoBoundingCube::MaxNorth = 90.0;
double QGCGeoBoundingCube::MaxSouth = -90.0;
double QGCGeoBoundingCube::MaxWest = -180.0;
double QGCGeoBoundingCube::MaxEast = 180.0;

//-----------------------------------------------------------------------------
QGCGeoBoundingCube::QGCGeoBoundingCube(QObject* parent)
    : QObject(parent)
{
    reset();
}

//-----------------------------------------------------------------------------
QGCGeoBoundingCube QGCGeoBoundingCube::around(const QList<QGeoCoordinate>& coordinates)
{
    QList<double> longitudes;
    double north = MaxSouth;
    double south = MaxNorth;
    double bottom = 100000.0;
    double top = 0.0;
    for (const QGeoCoordinate& coordinate : coordinates) {
        if (!coordinate.isValid()) {
            continue;
        }
        longitudes.append(coordinate.longitude());
        north = fmax(north, coordinate.latitude());
        south = fmin(south, coordinate.latitude());
        bottom = fmin(bottom, coordinate.altitude());
        top = fmax(top, coordinate.altitude());
    }
    if (longitudes.isEmpty()) {
        return QGCGeoBoundingCube();
    }

    // The range is the whole circle less the widest gap between neighbors
    std::sort(longitudes.begin(), longitudes.end());
    double west = longitudes.first();
    double east = longitudes.last();
    double widestGap = (west + 360.0) - east;
    for (int i = 1; i < longitudes.count(); i++) {
        const double gap = longitudes[i] - longitudes[i - 1];
        if (gap > widestGap) {
            widestGap = gap;
            west = longitudes[i];
            east = longitudes[i - 1];
        }
    }
    return QGCGeoBoundingCube(QGeoCoordinate(north, west, bottom), QGeoCoordinate(south, east, top));
}

//-----------------------------------------------------------------------------
bool QGCGeoBoundingCube::isValid() const
{
    // Not by longitude: a cube can have its west edge at 180 or its east edge at -180, on the antimeridian
    return pointNW.isValid() && pointSE.isValid() && pointNW.latitude() != MaxSouth && pointSE.latitude() != MaxNorth && pointNW.altitude() < MaxAlt && pointSE.altitude() > MinAlt;
}

//-----------------------------------------------------------------------------
void QGCGeoBoundingCube::reset()
{
    pointNW = QGeoCoordinate(MaxSouth, MaxEast, MaxAlt);
    pointSE = QGeoCoordinate(MaxNorth, MaxWest, MinAlt);
}

//-----------------------------------------------------------------------------
QGeoCoordinate QGCGeoBoundingCube::center() const
{
    if (!isValid()) {
        return QGeoCoordinate();
    }
    double lat = (((pointNW.latitude() + 90.0) + (pointSE.latitude() + 90.0)) / 2.0) - 90.0;
    // East is less than west for a cube over the antimeridian
    const double east = pointSE.longitude() + ((pointSE.longitude() < pointNW.longitude()) ? 360.0 : 0.0);
    double lon = (pointNW.longitude() + east) / 2.0;
    if (lon > 180.0) {
        lon -= 360.0;
    }
    double alt = (pointNW.altitude() + pointSE.altitude()) / 2.0;
    return QGeoCoordinate(lat, lon, alt);
}

//-----------------------------------------------------------------------------
QList<QGeoCoordinate> QGCGeoBoundingCube::polygon2D(double clipTo) const
{
    QList<QGeoCoordinate> coords;
    if (isValid()) {
        //-- Should we clip it?
        if (clipTo > 0.0 && area() > clipTo) {
            //-- Clip it to a square of given area centered on current bounding box center.
            double side = sqrt(clipTo);
            QGeoCoordinate c = center();
            double a = pow((side * 0.5), 2);
            double h = sqrt(a + a) * 1000.0;
            QGeoCoordinate nw = c.atDistanceAndAzimuth(h, 315.0);
            QGeoCoordinate se = c.atDistanceAndAzimuth(h, 135.0);
            coords.append(QGeoCoordinate(nw.latitude(), nw.longitude(), se.altitude()));
            coords.append(QGeoCoordinate(nw.latitude(), se.longitude(), se.altitude()));
            coords.append(QGeoCoordinate(se.latitude(), se.longitude(), se.altitude()));
            coords.append(QGeoCoordinate(se.latitude(), nw.longitude(), se.altitude()));
            coords.append(QGeoCoordinate(nw.latitude(), nw.longitude(), se.altitude()));
        } else {
            coords.append(QGeoCoordinate(pointNW.latitude(), pointNW.longitude(), pointSE.altitude()));
            coords.append(QGeoCoordinate(pointNW.latitude(), pointSE.longitude(), pointSE.altitude()));
            coords.append(QGeoCoordinate(pointSE.latitude(), pointSE.longitude(), pointSE.altitude()));
            coords.append(QGeoCoordinate(pointSE.latitude(), pointNW.longitude(), pointSE.altitude()));
            coords.append(QGeoCoordinate(pointNW.latitude(), pointNW.longitude(), pointSE.altitude()));
        }
    }
    return coords;
}

//-----------------------------------------------------------------------------
bool QGCGeoBoundingCube::operator==(const QList<QGeoCoordinate>& coords) const
{
    QList<QGeoCoordinate> c = polygon2D();
    if (c.size() != coords.size()) {
        return false;
    }
    for (int i = 0; i < c.size(); i++) {
        if (c[i] != coords[i]) {
            return false;
        }
    }
    return true;
}

//-----------------------------------------------------------------------------
double QGCGeoBoundingCube::width() const
{
    if (!isValid()) {
        return 0.0;
    }
    QGeoCoordinate ne = QGeoCoordinate(pointNW.latitude(), pointSE.longitude());
    return pointNW.distanceTo(ne);
}

//-----------------------------------------------------------------------------
double QGCGeoBoundingCube::height() const
{
    if (!isValid()) {
        return 0.0;
    }
    QGeoCoordinate sw = QGeoCoordinate(pointSE.latitude(), pointNW.longitude());
    return pointNW.distanceTo(sw);
}

//-----------------------------------------------------------------------------
double QGCGeoBoundingCube::area() const
{
    if (!isValid()) {
        return 0.0;
    }
    // Area in km^2
    double a = (height() / 1000.0) * (width() / 1000.0);
    return a;
}

//-----------------------------------------------------------------------------
double QGCGeoBoundingCube::radius() const
{
    if (!isValid()) {
        return 0.0;
    }
    return pointNW.distanceTo(pointSE) / 2.0;
}
