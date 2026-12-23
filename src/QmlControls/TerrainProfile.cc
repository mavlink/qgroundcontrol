#include "TerrainProfile.h"

#include "ComplexMissionItem.h"
#include "FlightPathSegment.h"
#include "MissionController.h"
#include "QGCApplication.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SimpleMissionItem.h"

QGC_LOGGING_CATEGORY(TerrainProfileLog, "Terrain.TerrainProfile")

TerrainProfile::TerrainProfile(QQuickItem* parent)
    : QQuickItem(parent)
{
    connect(this, &QQuickItem::heightChanged, this, &TerrainProfile::_updateProfile);

    connect(this, &TerrainProfile::_updateSignal, this, &TerrainProfile::_updateProfile, Qt::QueuedConnection);
    qgcApp()->addCompressedSignal(QMetaMethod::fromSignal(&TerrainProfile::_updateSignal));
}

void TerrainProfile::setVisibleWidth(double visibleWidth)
{
    if (qFuzzyCompare(_visibleWidth, visibleWidth)) {
        return;
    }
    _visibleWidth = visibleWidth;
    emit visibleWidthChanged();
}

void TerrainProfile::componentComplete(void)
{
    QQuickItem::componentComplete();
}

void TerrainProfile::setMissionController(MissionController* missionController)
{
    if (missionController != _missionController) {
        _missionController = missionController;
        _visualItems = _missionController->visualItems();

        emit missionControllerChanged();

        connect(_missionController, &MissionController::visualItemsReset, this, &TerrainProfile::_newVisualItems);
        connect(this, &TerrainProfile::visibleWidthChanged, this, &TerrainProfile::_updateSignal, Qt::QueuedConnection);
        connect(_missionController, &MissionController::recalcTerrainProfile, this, &TerrainProfile::_updateSignal, Qt::QueuedConnection);

        emit _updateSignal();
    }
}

void TerrainProfile::_newVisualItems(void)
{
    _visualItems = _missionController->visualItems();
    emit _updateSignal();
}

void TerrainProfile::_updateSegmentCounts(FlightPathSegment* segment, int& cFlightProfileSegments, int& cTerrainProfilePoints, int& cMissingTerrainSegments,
                                          int& cTerrainCollisionSegments, double& minProfileHeight, double& maxProfileHeight)
{
    if (_shouldAddFlightProfileSegment(segment)) {
        if (segment->segmentType() == FlightPathSegment::SegmentTypeTerrainFrame) {
            cFlightProfileSegments += segment->amslTerrainHeights().count() - 1;
        } else {
            cFlightProfileSegments++;
        }
    }

    if (_shouldAddMissingTerrainSegment(segment)) {
        cMissingTerrainSegments += 1;
    } else {
        cTerrainProfilePoints += segment->amslTerrainHeights().count();
        for (int i = 0; i < segment->amslTerrainHeights().count(); i++) {
            minProfileHeight = std::fmin(minProfileHeight, segment->amslTerrainHeights()[i].value<double>());
            maxProfileHeight = std::fmax(maxProfileHeight, segment->amslTerrainHeights()[i].value<double>());
        }
    }
    // A spline can overshoot its waypoint altitudes, so its samples take part in the vertical bounds too
    for (const QVariant& sample : segment->splinePath()) {
        const double sampleAlt = sample.value<QGeoCoordinate>().altitude();
        if (!qIsNaN(sampleAlt)) {
            minProfileHeight = std::fmin(minProfileHeight, sampleAlt);
            maxProfileHeight = std::fmax(maxProfileHeight, sampleAlt);
        }
    }
    if (segment->terrainCollision()) {
        cTerrainCollisionSegments++;
    }
}

void TerrainProfile::_updateProfile(void)
{
    if (!_missionController || !_visualItems) {
        return;
    }

    int cTerrainProfilePoints = 0;
    int cMissingTerrainSegments = 0;
    int cFlightProfileSegments = 0;
    int cTerrainCollisionSegments = 0;
    double minProfileHeight = qQNaN();
    double maxProfileHeight = qQNaN();

    for (int viIndex = 0; viIndex < _visualItems->count(); viIndex++) {
        VisualMissionItem* visualItem = _visualItems->value<VisualMissionItem*>(viIndex);
        ComplexMissionItem* complexItem = _visualItems->value<ComplexMissionItem*>(viIndex);

        if (visualItem->simpleFlightPathSegment()) {
            FlightPathSegment* segment = visualItem->simpleFlightPathSegment();
            _updateSegmentCounts(segment, cFlightProfileSegments, cTerrainProfilePoints, cMissingTerrainSegments, cTerrainCollisionSegments, minProfileHeight, maxProfileHeight);
        }

        if (complexItem) {
            for (int segmentIndex = 0; segmentIndex < complexItem->flightPathSegments()->count(); segmentIndex++) {
                FlightPathSegment* segment = complexItem->flightPathSegments()->value<FlightPathSegment*>(segmentIndex);
                _updateSegmentCounts(
                    segment, cFlightProfileSegments, cTerrainProfilePoints, cMissingTerrainSegments, cTerrainCollisionSegments, minProfileHeight, maxProfileHeight);
            }
        }
    }

    _minAMSLAlt = std::fmin(_missionController->minAMSLAltitude(), minProfileHeight);
    _maxAMSLAlt = std::fmax(_missionController->maxAMSLAltitude(), maxProfileHeight);

    double amslAltRange = _maxAMSLAlt - _minAMSLAlt;
    double amslAltRangeBuffer = amslAltRange * 0.1;
    _maxAMSLAlt += amslAltRangeBuffer;
    if (_minAMSLAlt > 0.0) {
        _minAMSLAlt -= amslAltRangeBuffer;
        _minAMSLAlt = std::fmax(_minAMSLAlt, 0.0);
    }

    const double missionTotalDistance = _missionController->missionTotalDistance();
    _pixelsPerMeter = (missionTotalDistance > 0.0) ? (_visibleWidth / missionTotalDistance) : 0.0;

    static int counter = 0;
    qCDebug(TerrainProfileLog).noquote()
        << "counter" << counter++ << "\n\tmissionController minAMSLAltitude" << _missionController->minAMSLAltitude() << "\n\tmissionController maxAMSLAltitude"
        << _missionController->maxAMSLAltitude() << "\n\tcFlightProfileSegments" << cFlightProfileSegments << "\n\tcTerrainProfilePoints" << cTerrainProfilePoints
        << "\n\tcMissingTerrainSegments" << cMissingTerrainSegments << "\n\tcTerrainCollisionSegments" << cTerrainCollisionSegments << "\n\t_minAMSLAlt" << _minAMSLAlt
        << "\n\t_maxAMSLAlt" << _maxAMSLAlt << "\n\tmaxProfileHeight" << maxProfileHeight;

    setImplicitWidth(_visibleWidth);
    setWidth(implicitWidth());

    emit pixelsPerMeterChanged();
    emit minAMSLAltChanged();
    emit maxAMSLAltChanged();
    emit profileChanged();
}

void TerrainProfile::updateSeries(QXYSeries* terrainSeries, QXYSeries* flightSeries, QXYSeries* missingSeries, QXYSeries* collisionSeries)
{
    if (!_missionController || !_visualItems || _visualItems->count() == 0) {
        return;
    }

    QList<QPointF> terrainPoints;
    QList<QPointF> flightPoints;
    QList<QPointF> missingPoints;
    QList<QPointF> collisionPoints;

    double currentDistance = 0;

    // Walk the mission in flight order so DO_JUMP loops repeat their legs along the distance
    // axis instead of leaving the repeated distance empty
    const QList<int> flightWalk = _missionController->flightWalk();

    // Mirrors the flight status recalc: legs are flown between coordinate items, and DO_JUMP
    // items neither fly to nor interrupt a leg. A leg is the last item's outgoing segment when
    // the walk went to that segment's destination, otherwise it is a synthesized DO_JUMP leg.
    bool foundRTL = false;
    int lastFlyThroughIndex = 0;
    VisualMissionItem* lastFlyThroughItem = _visualItems->value<VisualMissionItem*>(0);

    for (int w = 0; w < flightWalk.count(); w++) {
        const int itemIndex = flightWalk[w];
        VisualMissionItem* item = _visualItems->value<VisualMissionItem*>(itemIndex);
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(item);

        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            foundRTL = true;
        }

        if (itemIndex == 0 || foundRTL || !item->specifiesCoordinate() || item->isStandaloneCoordinate()) {
            continue;
        }

        FlightPathSegment* outgoingSegment = lastFlyThroughItem->simpleFlightPathSegment();
        const bool legIsCachedSegment =
            outgoingSegment &&
            outgoingSegment->coordinate2().distanceTo(item->entryCoordinate()) < 1.0;  // 1 m: duplicate locations

        if (legIsCachedSegment) {
            _addTerrainPoints(outgoingSegment, currentDistance, terrainPoints);
            _addFlightPoints(outgoingSegment, currentDistance, flightPoints);
            _addMissingPoints(outgoingSegment, currentDistance, missingPoints);
            _addCollisionPoints(outgoingSegment, currentDistance, collisionPoints);

            currentDistance += outgoingSegment->totalDistance();
        } else if ((lastFlyThroughIndex != 0 || outgoingSegment) && !lastFlyThroughItem->isLandCommand()) {
            // The recalc does not count the home leg without a takeoff item nor a leg from a
            // land item, so neither do we
            currentDistance += _addJumpLegPoints(lastFlyThroughItem, item, currentDistance, terrainPoints, flightPoints,
                                                 missingPoints);
        }

        lastFlyThroughIndex = itemIndex;
        lastFlyThroughItem = item;

        if (ComplexMissionItem* complexItem = qobject_cast<ComplexMissionItem*>(item)) {
            // The recalc counts the distance inside complex items as well
            if (complexItem->flightPathSegments()->count() == 0) {
                currentDistance += complexItem->complexDistance();
            } else {
                for (int segmentIndex = 0; segmentIndex < complexItem->flightPathSegments()->count(); segmentIndex++) {
                    FlightPathSegment* segment = complexItem->flightPathSegments()->value<FlightPathSegment*>(segmentIndex);

                    _addTerrainPoints(segment, currentDistance, terrainPoints);
                    _addFlightPoints(segment, currentDistance, flightPoints);
                    _addMissingPoints(segment, currentDistance, missingPoints);
                    _addCollisionPoints(segment, currentDistance, collisionPoints);

                    currentDistance += segment->totalDistance();
                }
            }
        }
    }

    // Using clear/append instead of replace works around bugs in QtGraphs where you end up with parts of old series data showing.
    if (terrainSeries) {
        terrainSeries->clear();
        terrainSeries->append(terrainPoints);
    }
    if (flightSeries) {
        flightSeries->clear();
        flightSeries->append(flightPoints);
    }
    if (missingSeries) {
        missingSeries->clear();
        missingSeries->append(missingPoints);
    }
    if (collisionSeries) {
        collisionSeries->clear();
        collisionSeries->append(collisionPoints);
    }

    qCDebug(TerrainProfileLog).noquote() << QStringLiteral("updateSeries terrainPoints:%1 flightPoints:%2 missingPoints:%3 collisionPoints:%4")
                                                .arg(terrainPoints.count())
                                                .arg(flightPoints.count())
                                                .arg(missingPoints.count())
                                                .arg(collisionPoints.count());
}

double TerrainProfile::_addJumpLegPoints(VisualMissionItem* fromItem, VisualMissionItem* toItem, double currentDistance,
                                         QList<QPointF>& terrainPoints, QList<QPointF>& flightPoints,
                                         QList<QPointF>& missingPoints)
{
    // A DO_JUMP leg has no cached segment: the vehicle jumps from the last item it flew to (the
    // jump item specifies no coordinate), so the flown leg is the geodesic between the two items
    // (as calcPrevWaypointValues does), with no terrain samples along it
    const QGeoCoordinate fromCoord = fromItem->exitCoordinate();
    const QGeoCoordinate toCoord = toItem->entryCoordinate();

    if (!fromCoord.isValid() || !toCoord.isValid()) {
        return 0;
    }

    const double distance = fromCoord.distanceTo(toCoord);
    const double srcAMSLAlt = fromItem->amslExitAlt();
    const double dstAMSLAlt = toItem->amslEntryAlt();

    if (qIsNaN(srcAMSLAlt) || qIsNaN(dstAMSLAlt)) {
        if (!flightPoints.isEmpty()) {
            flightPoints.append(QPointF(currentDistance * _horizontalScale, qQNaN()));
        }
    } else {
        flightPoints.append(QPointF(currentDistance * _horizontalScale, srcAMSLAlt * _verticalScale));
        flightPoints.append(QPointF((currentDistance + distance) * _horizontalScale, dstAMSLAlt * _verticalScale));
    }

    // No terrain samples: break the terrain line and flag the leg as missing terrain
    if (!terrainPoints.isEmpty()) {
        terrainPoints.append(QPointF(qQNaN(), qQNaN()));
    }
    if (!missingPoints.isEmpty()) {
        missingPoints.append(QPointF(currentDistance * _horizontalScale, qQNaN()));
    }
    const double minAlt = _minAMSLAlt * _verticalScale;
    missingPoints.append(QPointF(currentDistance * _horizontalScale, minAlt));
    missingPoints.append(QPointF((currentDistance + distance) * _horizontalScale, minAlt));

    return distance;
}

void TerrainProfile::_addTerrainPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points)
{
    if (_shouldAddMissingTerrainSegment(segment)) {
        if (!points.isEmpty()) {
            points.append(QPointF(qQNaN(), qQNaN()));
        }
        return;
    }

    double terrainDistance = 0;
    for (int heightIndex = 0; heightIndex < segment->amslTerrainHeights().count(); heightIndex++) {
        if (heightIndex > 0) {
            terrainDistance += segment->distanceBetween();
        }

        const double amslTerrainHeight = segment->amslTerrainHeights()[heightIndex].value<double>() * _verticalScale;
        points.append(QPointF((currentDistance + terrainDistance) * _horizontalScale, amslTerrainHeight));
    }
}

void TerrainProfile::_addFlightPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points)
{
    if (!_shouldAddFlightProfileSegment(segment)) {
        if (!points.isEmpty()) {
            points.append(QPointF(currentDistance * _horizontalScale, qQNaN()));
        }
        return;
    }

    if (segment->segmentType() == FlightPathSegment::SegmentTypeTerrainFrame) {
        _addTerrainFrameAltitudePoints(segment, currentDistance, points);
    } else {
        _addFlightAltitudePoints(segment, currentDistance, points);
    }
}

// The flown altitude over each terrain sample of a terrain-frame leg
void TerrainProfile::_addTerrainFrameAltitudePoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points)
{
    // A spline with no horizontal extent has a terrain sample only at each end, so the altitudes in between come
    // from its own samples
    if (segment->splineSampleDistances().count() > 1 && segment->totalDistance() <= 0) {
        _addFlightAltitudePoints(segment, currentDistance, points);
        return;
    }

    double terrainDistance = 0;
    for (int heightIndex = 0; heightIndex < segment->amslTerrainHeights().count(); heightIndex++) {
        if (heightIndex > 0) {
            terrainDistance += segment->distanceBetween();
        }

        points.append(QPointF((currentDistance + terrainDistance) * _horizontalScale, segment->terrainFrameAltitudeAt(heightIndex, terrainDistance) * _verticalScale));
    }
}

// The flown altitude along the leg: at every spline sample for a spline leg, otherwise a straight ramp
void TerrainProfile::_addFlightAltitudePoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points)
{
    const QList<double>& sampleDistances = segment->splineSampleDistances();
    if (sampleDistances.count() > 1) {
        // Each sample's own altitude, which also covers a vertical spline whose samples all share one distance
        for (int i = 0; i < sampleDistances.count(); i++) {
            const double sampleAlt = segment->splinePath()[i].value<QGeoCoordinate>().altitude();
            const double altitude = qIsNaN(sampleAlt) ? segment->amslAltitudeAtDistance(sampleDistances[i]) : sampleAlt;
            points.append(QPointF((currentDistance + sampleDistances[i]) * _horizontalScale, altitude * _verticalScale));
        }
    } else {
        points.append(QPointF(currentDistance * _horizontalScale, segment->coord1AMSLAlt() * _verticalScale));
        points.append(QPointF((currentDistance + segment->totalDistance()) * _horizontalScale, segment->coord2AMSLAlt() * _verticalScale));
    }
}

void TerrainProfile::_addMissingPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points)
{
    if (_shouldAddMissingTerrainSegment(segment)) {
        if (!points.isEmpty()) {
            points.append(QPointF(currentDistance * _horizontalScale, qQNaN()));
        }
        // Along the bottom of the chart, which starts at 0 while no altitude is known
        const double minAlt = qIsNaN(_minAMSLAlt) ? 0.0 : (_minAMSLAlt * _verticalScale);
        points.append(QPointF(currentDistance * _horizontalScale, minAlt));
        points.append(QPointF((currentDistance + segment->totalDistance()) * _horizontalScale, minAlt));
    }
}

void TerrainProfile::_addCollisionPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points)
{
    if (segment->terrainCollision()) {
        if (!points.isEmpty()) {
            points.append(QPointF(currentDistance * _horizontalScale, qQNaN()));
        }
        if (segment->segmentType() == FlightPathSegment::SegmentTypeTerrainFrame) {
            _addTerrainFrameAltitudePoints(segment, currentDistance, points);
        } else {
            _addFlightAltitudePoints(segment, currentDistance, points);
        }
    }
}

bool TerrainProfile::_shouldAddFlightProfileSegment(FlightPathSegment* segment)
{
    bool shouldAdd = !qIsNaN(segment->coord1AMSLAlt()) && !qIsNaN(segment->coord2AMSLAlt());
    if (segment->segmentType() == FlightPathSegment::SegmentTypeTerrainFrame) {
        shouldAdd &= segment->amslTerrainHeights().count() != 0;
    }
    return shouldAdd;
}

bool TerrainProfile::_shouldAddMissingTerrainSegment(FlightPathSegment* segment)
{
    return segment->amslTerrainHeights().count() == 0;
}
