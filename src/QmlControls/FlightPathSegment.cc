#include "FlightPathSegment.h"

#include <cmath>
#include <utility>

#include <QtCore/QVariant>
#include <QtCore/QtMath>

#include "QGCLoggingCategory.h"
#include "QGCMath.h"
#include "TerrainElevation.h"

QGC_LOGGING_CATEGORY(FlightPathSegmentLog, "Plan.FlightPathSegment")

FlightPathSegment::FlightPathSegment(SegmentType segmentType, const QGeoCoordinate& coord1, double amslCoord1Alt, const QGeoCoordinate& coord2, double amslCoord2Alt,
                                     bool queryTerrainData, QObject* parent)
    : QObject(parent)
    , _coord1(coord1)
    , _coord2(coord2)
    , _coord1AMSLAlt(amslCoord1Alt)
    , _coord2AMSLAlt(amslCoord2Alt)
    , _queryTerrainData(queryTerrainData)
    , _segmentType(segmentType)
{
    _delayedTerrainPathQueryTimer.setSingleShot(true);
    _delayedTerrainPathQueryTimer.setInterval(200);
    _delayedTerrainPathQueryTimer.callOnTimeout(this, &FlightPathSegment::_sendTerrainPathQuery);
    _updateTotalDistance();

    qCDebug(FlightPathSegmentLog) << this << "new" << coord1 << coord2 << amslCoord1Alt << amslCoord2Alt << _totalDistance;

    _sendTerrainPathQuery();
}

void FlightPathSegment::setCoordinate1(const QGeoCoordinate& coordinate)
{
    if (_coord1 != coordinate) {
        _coord1 = coordinate;
        _updateTotalDistance();
        emit coordinate1Changed(_coord1);
        _scheduleTerrainPathQuery();
    }
}

void FlightPathSegment::setCoordinate2(const QGeoCoordinate& coordinate)
{
    if (_coord2 != coordinate) {
        _coord2 = coordinate;
        _updateTotalDistance();
        emit coordinate2Changed(_coord2);
        _scheduleTerrainPathQuery();
    }
}

void FlightPathSegment::setCoord1AMSLAlt(double alt)
{
    if (!QGC::fuzzyCompare(alt, _coord1AMSLAlt)) {
        _coord1AMSLAlt = alt;
        emit coord1AMSLAltChanged();
        _updateTerrainCollision();
    }
}

void FlightPathSegment::setCoord2AMSLAlt(double alt)
{
    if (!QGC::fuzzyCompare(alt, _coord2AMSLAlt)) {
        _coord2AMSLAlt = alt;
        emit coord2AMSLAltChanged();
        _updateTerrainCollision();
    }
}

bool FlightPathSegment::setSplinePath(const QVariantList& splinePath)
{
    if (_splinePath == splinePath) {
        return false;
    }
    _splinePath = splinePath;

    _splineSampleDistances.clear();
    double distance = 0;
    for (int i = 0; i < _splinePath.count(); i++) {
        if (i > 0) {
            distance += _splinePath[i - 1].value<QGeoCoordinate>().distanceTo(_splinePath[i].value<QGeoCoordinate>());
        }
        _splineSampleDistances.append(distance);
    }

    _updateTotalDistance();
    emit splinePathChanged();
    // The terrain under the leg follows the samples, so it must be sampled again
    _scheduleTerrainPathQuery();
    return true;
}

int FlightPathSegment::_splineSpanAtDistance(double distance, double& fraction) const
{
    int span = 0;
    while (span < _splineSampleDistances.count() - 2 && _splineSampleDistances[span + 1] < distance) {
        span++;
    }
    const double spanLength = _splineSampleDistances[span + 1] - _splineSampleDistances[span];
    fraction = spanLength > 0 ? qBound(0.0, (distance - _splineSampleDistances[span]) / spanLength, 1.0) : 0.0;
    return span;
}

double FlightPathSegment::amslAltitudeAtDistance(double distance) const
{
    if (_splineSampleDistances.count() > 1) {
        double fraction = 0;
        const int span = _splineSpanAtDistance(distance, fraction);
        const double fromAlt = _splinePath[span].value<QGeoCoordinate>().altitude();
        const double toAlt = _splinePath[span + 1].value<QGeoCoordinate>().altitude();
        if (!qIsNaN(fromAlt) && !qIsNaN(toAlt)) {
            return fromAlt + ((toAlt - fromAlt) * fraction);
        }
    }

    if (_totalDistance <= 0) {
        return _coord1AMSLAlt;
    }
    return _coord1AMSLAlt + ((_coord2AMSLAlt - _coord1AMSLAlt) * qBound(0.0, distance / _totalDistance, 1.0));
}

QGeoCoordinate FlightPathSegment::midpoint() const
{
    const double halfDistance = _totalDistance / 2;
    const QGeoCoordinate point = coordinateAtDistance(halfDistance);
    if (!point.isValid()) {
        return QGeoCoordinate();
    }

    // A climb straight up has no distance to be halfway along: its midpoint is halfway up
    const double altitude = (_totalDistance > 0) ? amslAltitudeAtDistance(halfDistance) : ((_coord1AMSLAlt + _coord2AMSLAlt) / 2);
    return QGeoCoordinate(point.latitude(), point.longitude(), altitude);
}

QGeoCoordinate FlightPathSegment::coordinateAtDistance(double distance) const
{
    if (!_coord1.isValid() || !_coord2.isValid()) {
        return QGeoCoordinate();
    }

    QGeoCoordinate from = _coord1;
    QGeoCoordinate to = _coord2;
    double fraction = _totalDistance > 0 ? qBound(0.0, distance / _totalDistance, 1.0) : 0.0;
    if (_splineSampleDistances.count() > 1) {
        const int span = _splineSpanAtDistance(distance, fraction);
        from = _splinePath[span].value<QGeoCoordinate>();
        to = _splinePath[span + 1].value<QGeoCoordinate>();
    }

    const QGeoCoordinate point = from.atDistanceAndAzimuth(from.distanceTo(to) * fraction, from.azimuthTo(to));
    return QGeoCoordinate(point.latitude(), point.longitude());
}

QGeoCoordinate FlightPathSegment::pointAtDistance(double distance) const
{
    QGeoCoordinate point = coordinateAtDistance(distance);
    if (!point.isValid()) {
        return point;
    }
    if ((_segmentType != SegmentTypeTerrainFrame) || (_totalDistance <= 0)) {
        point.setAltitude(amslAltitudeAtDistance(distance));
        return point;
    }

    // Heights retained while a query runs belong to the previous position of this leg.
    const int last = static_cast<int>(_amslTerrainHeights.count()) - 1;
    if (_terrainQueryPending || (last < 1)) {
        return point;
    }

    // Straight legs use QGeoCoordinate distances, but the terrain query samples a WGS84 geodesic.
    // Both include the two endpoints at fractions 0 and 1. Their lengths in meters can differ.
    const double position = qBound(0.0, distance / _totalDistance, 1.0) * last;
    const int span = qMin(qFloor(position), last - 1);
    const double spacing = _totalDistance / last;
    const double startAlt = terrainFrameAltitudeAt(span, span * spacing);
    const double endAlt = terrainFrameAltitudeAt(span + 1, (span + 1) * spacing);
    point.setAltitude(startAlt + ((endAlt - startAlt) * (position - span)));
    return point;
}

TerrainClearance::Leg FlightPathSegment::clearanceLeg(SegmentType type) const
{
    TerrainClearance::Leg leg{.length = _totalDistance, .samples = _clearanceSamples()};
    switch (type) {
    case SegmentTypeTakeoff:
        leg.checkMinimum = false;
        leg.hitIgnoreBegin = TerrainClearance::kHitIgnoreMeters;
        break;
    case SegmentTypeLand:
        leg.checkMinimum = false;
        leg.hitIgnoreEnd = TerrainClearance::kHitIgnoreMeters;
        break;
    case SegmentTypeTerrainFrame:
        // Rides the terrain at a clearance between those of its ends. Only a spline's own shape can take it below.
        leg.checkHits = _splineSampleDistances.count() > 1;
        break;
    case SegmentTypeGeneric:
        break;
    }
    return leg;
}

QList<TerrainClearance::Sample> FlightPathSegment::_clearanceSamples() const
{
    // Heights which are still there while a query is pending belong to where the leg was before
    const bool terrainKnown = !_terrainQueryPending && !_amslTerrainHeights.isEmpty();
    const bool terrainFrame = _segmentType == SegmentTypeTerrainFrame;
    const bool vertical = _totalDistance <= 0;
    QList<TerrainClearance::Sample> samples;

    if (terrainKnown && !vertical) {
        const qsizetype last = _amslTerrainHeights.count() - 1;
        for (qsizetype i = 0; i <= last; i++) {
            const double distance = (i == last) ? _totalDistance : qMin(i * _distanceBetween, _totalDistance);
            samples.append({.distance = distance,
                            .flightAlt = terrainFrame ? terrainFrameAltitudeAt(i, distance) : amslAltitudeAtDistance(distance),
                            .terrainAlt = _amslTerrainHeights[i].toDouble()});
        }
        return samples;
    }

    const double terrainAlt = terrainKnown ? _amslTerrainHeights.first().toDouble() : qQNaN();
    // How a leg which follows the terrain gets from one end to the other isn't known without it
    const bool altitudeKnown = !terrainFrame || vertical;
    samples.append({.distance = 0, .flightAlt = altitudeKnown ? _coord1AMSLAlt : qQNaN(), .terrainAlt = terrainAlt});
    if (altitudeKnown) {
        for (qsizetype i = 1; i < _splineSampleDistances.count() - 1; i++) {
            samples.append({.distance = _splineSampleDistances[i], .flightAlt = _splinePath[i].value<QGeoCoordinate>().altitude(), .terrainAlt = terrainAlt});
        }
    }
    samples.append({.distance = _totalDistance, .flightAlt = altitudeKnown ? _coord2AMSLAlt : qQNaN(), .terrainAlt = terrainAlt});
    return samples;
}

double FlightPathSegment::splineParameterAtDistance(double distance) const
{
    if (_splineSampleDistances.count() > 1) {
        double fraction = 0;
        const int span = _splineSpanAtDistance(distance, fraction);
        return (span + fraction) / static_cast<double>(_splineSampleDistances.count() - 1);
    }

    return _totalDistance > 0 ? qBound(0.0, distance / _totalDistance, 1.0) : 0.0;
}

double FlightPathSegment::terrainFrameAltitudeAt(int heightIndex, double distance) const
{
    if (heightIndex < 0 || heightIndex >= _amslTerrainHeights.count()) {
        return qQNaN();
    }

    // Terrain clearance ramps linearly from origin AGL to destination AGL (ArduPilot AC_WPNav terrain offset).
    // The last sample is pinned to the destination clearance: accumulated sample distance can drift from
    // totalDistance, and a zero-length leg would otherwise never reach it. A spline ramps in the curve's own
    // parameter, as its samples and the GeoMap ribbon do.
    const bool lastSample = heightIndex == _amslTerrainHeights.count() - 1;
    const double fraction = lastSample ? 1.0 : splineParameterAtDistance(distance);
    const double beginClearance = _coord1AMSLAlt - _amslTerrainHeights.first().value<double>();
    const double endClearance = _coord2AMSLAlt - _amslTerrainHeights.last().value<double>();
    double altitude = _amslTerrainHeights[heightIndex].value<double>() + beginClearance + ((endClearance - beginClearance) * fraction);

    // A spline rises and dips around that ramp with its own vertical shape
    if (_splineSampleDistances.count() > 1 && !lastSample) {
        const double rampAlt = _coord1AMSLAlt + ((_coord2AMSLAlt - _coord1AMSLAlt) * fraction);
        const double splineShape = amslAltitudeAtDistance(distance) - rampAlt;
        if (!qIsNaN(splineShape)) {
            altitude += splineShape;
        }
    }
    return altitude;
}

QList<QGeoCoordinate> FlightPathSegment::_splineTerrainQueryCoords(double& distanceBetween) const
{
    QList<QGeoCoordinate> coordinates;

    const double totalDistance = _splineSampleDistances.last();
    const int numPoints = qMax(2, qCeil(totalDistance / TerrainElevation::kPathSpacingMeters) + 1);
    distanceBetween = totalDistance / (numPoints - 1);

    for (int i = 0; i < numPoints; i++) {
        double fraction = 0;
        const int span = _splineSpanAtDistance(i * distanceBetween, fraction);
        const QGeoCoordinate from = _splinePath[span].value<QGeoCoordinate>();
        const QGeoCoordinate to = _splinePath[span + 1].value<QGeoCoordinate>();
        coordinates.append(from.atDistanceAndAzimuth(from.distanceTo(to) * fraction, from.azimuthTo(to)));
    }

    return coordinates;
}

QVector3D FlightPathSegment::_localOffset(const QGeoCoordinate& from, const QGeoCoordinate& to)
{
    const double distance = from.distanceTo(to);
    const double azimuth = qDegreesToRadians(from.azimuthTo(to));
    const bool altitudesKnown = !qIsNaN(from.altitude()) && !qIsNaN(to.altitude());
    const double up = altitudesKnown ? to.altitude() - from.altitude() : 0.0;
    return QVector3D(distance * std::cos(azimuth), distance * std::sin(azimuth), up);
}

// ArduPilot flies a leg between two terrain-frame points in height above terrain rather than AMSL
QVector3D FlightPathSegment::_localOffset(const SplinePoint& from, const SplinePoint& to)
{
    QVector3D offset = _localOffset(from.coord, to.coord);
    if (from.terrainFrame && to.terrainFrame && !qIsNaN(from.aglAlt) && !qIsNaN(to.aglAlt)) {
        offset.setZ(to.aglAlt - from.aglAlt);
    }
    return offset;
}

// ArduPilot caps the tangents at four times the leg length so a curve cannot overshoot wildly
void FlightPathSegment::_capSplineTangents(const QVector3D& legOffset, QVector3D& originTangent, QVector3D& destinationTangent)
{
    const double tangentLength = originTangent.length() + destinationTangent.length();
    const double maxTangentLength = legOffset.length() * 4.0;
    if (tangentLength > maxTangentLength) {
        const double scale = maxTangentLength / tangentLength;
        originTangent *= scale;
        destinationTangent *= scale;
    }
}

// Cubic Hermite curve in a local north/east/up frame, matching ArduPilot's SplineCurve::set_origin_and_destination.
// The tangents must already be capped.
QVariantList FlightPathSegment::_hermiteSplinePath(const QGeoCoordinate& origin, const QGeoCoordinate& destination, const QVector3D& legOffset, const QVector3D& originTangent,
                                                   const QVector3D& destinationTangent)
{
    const QVector3D& destinationOffset = legOffset;

    const QVector3D h2 = (originTangent * -2.0) + (destinationOffset * 3.0) - destinationTangent;
    const QVector3D h3 = originTangent - (destinationOffset * 2.0) + destinationTangent;

    // Sample densely enough that the chords between samples stay close to the curve on long legs
    const double lengthEstimate = destinationOffset.length() + ((originTangent.length() + destinationTangent.length()) / 2.0);
    const int sampleCount = qBound(_minSplineSampleCount, qCeil(lengthEstimate / _splineSampleSpacingMeters), _maxSplineSampleCount);

    // A terrain-frame leg's vertical offset is a change in height above terrain, which need not match the change in
    // AMSL between the endpoints. Blending the difference in linearly keeps the samples continuous with both
    // endpoints, so a sample's deviation from the straight AMSL ramp is the curve's own vertical shape. While either
    // endpoint's altitude is unknown the rise is NaN, which leaves every sample in between unknown as well.
    const double amslRise = destination.altitude() - origin.altitude();
    const double verticalCorrection = amslRise - destinationOffset.z();

    QVariantList path;
    path.append(QVariant::fromValue(origin));
    for (int i = 1; i < sampleCount; i++) {
        const double t = static_cast<double>(i) / sampleCount;
        const QVector3D offset = (originTangent * t) + (h2 * t * t) + (h3 * t * t * t);
        const double up = offset.z() + (verticalCorrection * t);
        const double distance = std::hypot(offset.x(), offset.y());
        // A sample with no horizontal offset reuses the origin position exactly rather than taking a round trip
        // through the geodesic math.
        if (distance > 0) {
            const double azimuth = qRadiansToDegrees(std::atan2(offset.y(), offset.x()));
            path.append(QVariant::fromValue(origin.atDistanceAndAzimuth(distance, azimuth, up)));
        } else {
            path.append(QVariant::fromValue(QGeoCoordinate(origin.latitude(), origin.longitude(), origin.altitude() + up)));
        }
    }
    path.append(QVariant::fromValue(destination));

    return path;
}

QVariantList FlightPathSegment::splineSegmentPath(const QList<SplinePoint>& points, int index)
{
    if (index < 1 || index >= points.count()) {
        return QVariantList();
    }

    const SplinePoint& current = points[index];
    const SplinePoint& previous = points[index - 1];

    if (!current.spline || !current.coord.isValid() || !previous.coord.isValid()) {
        return QVariantList({QVariant::fromValue(previous.coord), QVariant::fromValue(current.coord)});
    }

    QVector3D originTangent;
    QVector3D destinationTangent;
    _splineTangents(points, index, originTangent, destinationTangent);

    return _hermiteSplinePath(previous.coord, current.coord, _localOffset(previous, current), originTangent, destinationTangent);
}

// Tangents follow AC_WPNav::set_spline_destination: the vehicle only carries velocity through a fly-through
// waypoint and only between legs flown in the same altitude frame, a previous spline leg hands over its own
// exit velocity as computed before capping (SplineCurve keeps the unscaled vector), and the exit velocity aims
// at the next target (through the current point when the next leg is also a spline). That handed-over velocity
// depends only on the previous leg's own neighbouring points, so only that one leg is computed first.
void FlightPathSegment::_splineTangents(const QList<SplinePoint>& points, int index, QVector3D& originTangent, QVector3D& destinationTangent)
{
    const bool followsSplineLeg = index > 1 && points[index - 1].spline && points[index - 1].flyThrough;

    QVector3D carriedTangent;
    for (int i = followsSplineLeg ? index - 1 : index; i <= index; i++) {
        const SplinePoint& current = points[i];
        const SplinePoint& previous = points[i - 1];
        originTangent = QVector3D();
        destinationTangent = QVector3D();

        if (i > 1 && previous.flyThrough && !previous.runStart && points[i - 2].coord.isValid() && previous.terrainFrame == current.terrainFrame) {
            originTangent = previous.spline ? carriedTangent : _localOffset(points[i - 2], previous);
        }

        if (i < points.count() - 1 && current.flyThrough) {
            const SplinePoint& next = points[i + 1];
            if (next.navTarget && !next.runStart && next.coord.isValid() && next.terrainFrame == current.terrainFrame) {
                destinationTangent = _localOffset(next.spline ? previous : current, next);
            }
        }

        // A zero-length leg leaves with no velocity at all (SplineCurve zeroes both ends of such a track)
        const QVector3D legOffset = _localOffset(previous, current);
        carriedTangent = legOffset.isNull() ? QVector3D() : destinationTangent;
        _capSplineTangents(legOffset, originTangent, destinationTangent);
    }
}

void FlightPathSegment::_scheduleTerrainPathQuery()
{
    // Its answer is for where the leg was before
    _terrainRequest.cancel();
    _delayedTerrainPathQueryTimer.start();
    _setTerrainQueryPending(_queryTerrainData);
}

void FlightPathSegment::_setTerrainQueryPending(bool pending)
{
    if (pending != _terrainQueryPending) {
        _terrainQueryPending = pending;
        emit terrainQueryPendingChanged();
    }
}

void FlightPathSegment::_sendTerrainPathQuery(void)
{
    const bool query = _queryTerrainData && _coord1.isValid() && _coord2.isValid();
    _setTerrainQueryPending(query);
    if (query) {
        qCDebug(FlightPathSegmentLog) << this << "_sendTerrainPathQuery";

        // Clear old terrain data
        _amslTerrainHeights.clear();
        _distanceBetween = 0;
        emit distanceBetweenChanged(0);
        emit amslTerrainHeightsChanged();

        // Either request replaces one still in flight, whose answer is of no use any more
        if (_splineSampleDistances.count() > 1) {
            // A spline leg is sampled along its curve rather than along the chord between its endpoints
            double distanceBetween = 0;
            const QList<QGeoCoordinate> coordinates = _splineTerrainQueryCoords(distanceBetween);
            _terrainRequest = TerrainElevation::instance()->requestHeights(
                coordinates, this, [this, distanceBetween](const TerrainHeights& result) { _terrainHeightsReceived(result.ok(), distanceBetween, result.heights); });
        } else {
            _terrainRequest = TerrainElevation::instance()->requestPathHeights({_coord1, _coord2}, this, [this](const TerrainPathHeights& result) {
                if (result.ok()) {
                    const TerrainPathHeights::Segment& segment = result.segments.first();
                    _terrainHeightsReceived(true, segment.distanceBetween, segment.heights);
                } else {
                    _terrainHeightsReceived(false, 0, {});
                }
            });
        }
    }
}

void FlightPathSegment::_terrainHeightsReceived(bool success, double distanceBetween, const QList<double>& heights)
{
    qCDebug(FlightPathSegmentLog) << this << "_terrainHeightsReceived" << success << heights.count();
    _setTerrainQueryPending(false);
    if (success) {
        if (!QGC::fuzzyCompare(distanceBetween, _distanceBetween)) {
            _distanceBetween = distanceBetween;
            emit distanceBetweenChanged(_distanceBetween);
        }

        _amslTerrainHeights.clear();
        for (const double& amslTerrainHeight : heights) {
            _amslTerrainHeights.append(amslTerrainHeight);
        }
        emit amslTerrainHeightsChanged();
    }

    _updateTerrainCollision();
}

void FlightPathSegment::_updateTotalDistance(void)
{
    double newTotalDistance = 0;
    if (_splineSampleDistances.count() > 1) {
        newTotalDistance = _splineSampleDistances.last();
    } else if (_coord1.isValid() && _coord2.isValid()) {
        newTotalDistance = _coord1.distanceTo(_coord2);
    }

    if (!QGC::fuzzyCompare(newTotalDistance, _totalDistance)) {
        _totalDistance = newTotalDistance;
        emit totalDistanceChanged(_totalDistance);
    }
}

void FlightPathSegment::_updateTerrainCollision(void)
{
    // The answer updates it
    if (_terrainQueryPending) {
        return;
    }

    TerrainClearance::Leg leg = clearanceLeg(_segmentType);
    leg.checkMinimum = false;
    const bool newTerrainCollision = !TerrainClearance::evaluate({leg}, 0).places.isEmpty();

    qCDebug(FlightPathSegmentLog) << this << "_updateTerrainCollision new:old" << newTerrainCollision << _terrainCollision;

    if (newTerrainCollision != _terrainCollision) {
        _terrainCollision = newTerrainCollision;
        emit terrainCollisionChanged(_terrainCollision);
    }
}
