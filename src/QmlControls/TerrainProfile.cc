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
        connect(_visualItems, &QAbstractItemModel::rowsAboutToBeRemoved, this, &TerrainProfile::_clearChartPins);
        connect(_visualItems, &QAbstractItemModel::modelReset, this, &TerrainProfile::_clearChartPins);
        connect(this, &TerrainProfile::visibleWidthChanged, this, &TerrainProfile::_updateSignal, Qt::QueuedConnection);
        connect(_missionController, &MissionController::recalcTerrainProfile, this, &TerrainProfile::_updateSignal, Qt::QueuedConnection);

        emit _updateSignal();
    }
}

void TerrainProfile::_newVisualItems(void)
{
    _visualItems = _missionController->visualItems();

    // The jump leg segments are keyed by visual item index, which is invalid after a reset
    qDeleteAll(_jumpLegSegments);
    _jumpLegSegments.clear();

    emit _updateSignal();
}

void TerrainProfile::_clearChartPins(void)
{
    // The pinned visual items are about to be removed: drop the pins before the items are
    // deleted so the QML repeater never touches a deleted object
    if (!_chartPins.isEmpty()) {
        _chartPins.clear();
        emit chartPinsChanged();
    }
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

    const double profileDistance = _missionController->missionProfileDistance();
    _pixelsPerMeter = (profileDistance > 0.0) ? (_visibleWidth / profileDistance) : 0.0;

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
        _clearChartPins();
        return;
    }

    QList<QPointF> terrainPoints;
    QList<QPointF> flightPoints;
    QList<QPointF> missingPoints;
    QList<QPointF> collisionPoints;

    double currentDistance = 0;

    // Visual item index -> the axis distance of every pass the walk makes through the item
    QHash<int, QList<double>> walkDistances;

    // Walk the mission in flight order so DO_JUMP loops repeat their legs along the distance
    // axis instead of leaving the repeated distance empty
    const QList<int> flightWalk = _missionController->flightWalk();

    // Mirrors the flight status recalc: legs are flown between coordinate items, and DO_JUMP
    // items neither fly to nor interrupt a leg. A leg is the last item's outgoing segment when
    // the walk went to that segment's destination, otherwise it is a synthesized DO_JUMP leg.
    bool foundRTL = false;
    bool pastLandCommand = false;
    bool linkStartToHome = false;
    int lastFlyThroughIndex = 0;
    VisualMissionItem* lastFlyThroughItem = _visualItems->value<VisualMissionItem*>(0);

    for (int w = 0; w < flightWalk.count(); w++) {
        const int itemIndex = flightWalk[w];
        VisualMissionItem* item = _visualItems->value<VisualMissionItem*>(itemIndex);
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(item);

        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            foundRTL = true;
        }

        if (itemIndex == 0 && w == 0) {
            // The initial home marker sits at the axis origin and is never flown to, so it has no leg
            walkDistances[itemIndex].append(currentDistance);
            continue;
        }
        if (itemIndex == 0 && !foundRTL) {
            // A jump back to home starts the next leg at home, just as in the flight status recalc
            linkStartToHome = true;
        }
        if (foundRTL || !item->specifiesCoordinate() || item->isStandaloneCoordinate()) {
            if (item->isLandCommand()) {
                pastLandCommand = true;
            }
            continue;
        }

        FlightPathSegment* outgoingSegment = lastFlyThroughItem->simpleFlightPathSegment();
        const bool legIsCachedSegment = outgoingSegment && outgoingSegment->coordinate2() == item->entryCoordinate();

        if (legIsCachedSegment) {
            _addTerrainPoints(outgoingSegment, currentDistance, terrainPoints);
            _addFlightPoints(outgoingSegment, currentDistance, flightPoints);
            _addMissingPoints(outgoingSegment, currentDistance, missingPoints);
            _addCollisionPoints(outgoingSegment, currentDistance, collisionPoints);

            currentDistance += outgoingSegment->totalDistance();
        } else if ((lastFlyThroughIndex != 0 || outgoingSegment || linkStartToHome) && !lastFlyThroughItem->isLandCommand()) {
            // The recalc does not count the home leg without a takeoff item nor a leg from a
            // land item, so neither do we
            currentDistance +=
                _addJumpLegPoints(lastFlyThroughItem, item, lastFlyThroughIndex, itemIndex, currentDistance, terrainPoints, flightPoints, missingPoints, collisionPoints);
        }

        walkDistances[itemIndex].append(currentDistance);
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
        if (item->isLandCommand()) {
            pastLandCommand = true;
        }
    }

    // RTL is not a coordinate item, so the walk skips it after noticing the return. Its outgoing
    // segment on the last flown item is the return-to-home leg and must still be drawn.
    VisualMissionItem* homeItem = _visualItems->value<VisualMissionItem*>(0);
    if (foundRTL && !pastLandCommand && lastFlyThroughItem && lastFlyThroughItem != homeItem && homeItem->entryCoordinate().isValid()) {
        FlightPathSegment* returnSegment = lastFlyThroughItem->simpleFlightPathSegment();
        if (returnSegment && returnSegment->coordinate2() == homeItem->entryCoordinate()) {
            _addTerrainPoints(returnSegment, currentDistance, terrainPoints);
            _addFlightPoints(returnSegment, currentDistance, flightPoints);
            _addMissingPoints(returnSegment, currentDistance, missingPoints);
            _addCollisionPoints(returnSegment, currentDistance, collisionPoints);
        } else {
            _addJumpLegPoints(lastFlyThroughItem, homeItem, lastFlyThroughIndex, 0, currentDistance, terrainPoints, flightPoints, missingPoints, collisionPoints);
        }
    }

    // One marker per pass of every flown item. Anchored to the recalc's first-pass distance so
    // the first pass keeps its position even when the recalc and the walk disagree on the
    // accumulated distance (e.g. loiter distance, which the recalc counts but the axis does not).
    _chartPins.clear();
    for (int i = 0; i < _visualItems->count(); i++) {
        const QList<double> passDistances = walkDistances.value(i);
        if (passDistances.isEmpty()) {
            continue;
        }
        VisualMissionItem* item = _visualItems->value<VisualMissionItem*>(i);
        const double anchor = item->distanceFromStart() - passDistances.first();
        for (const double passDistance : passDistances) {
            QVariantMap pin;
            pin.insert(QStringLiteral("item"), QVariant::fromValue(item));
            pin.insert(QStringLiteral("distance"), anchor + passDistance);
            _chartPins.append(pin);
        }
    }
    emit chartPinsChanged();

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

double TerrainProfile::_addJumpLegPoints(VisualMissionItem* fromItem, VisualMissionItem* toItem, int fromIndex, int toIndex, double currentDistance, QList<QPointF>& terrainPoints,
                                         QList<QPointF>& flightPoints, QList<QPointF>& missingPoints, QList<QPointF>& collisionPoints)
{
    // A DO_JUMP leg has no segment on the items: the vehicle jumps from the last item it flew to
    // (the jump item itself specifies no coordinate), so the flown leg is the geodesic between
    // the two items (as calcPrevWaypointValues does). A synthesized segment gives the leg the
    // same terrain sampling as a flown leg, so the terrain line spans the jump once the query
    // completes instead of flagging the leg as missing terrain forever.
    const QGeoCoordinate fromCoord = fromItem->exitCoordinate();
    const QGeoCoordinate toCoord = toItem->entryCoordinate();

    if (!fromCoord.isValid() || !toCoord.isValid()) {
        return 0;
    }

    FlightPathSegment* segment = _jumpLegSegment(fromItem, toItem, fromIndex, toIndex);

    _addTerrainPoints(segment, currentDistance, terrainPoints);
    _addFlightPoints(segment, currentDistance, flightPoints);
    _addMissingPoints(segment, currentDistance, missingPoints);
    _addCollisionPoints(segment, currentDistance, collisionPoints);

    return segment->totalDistance();
}

FlightPathSegment* TerrainProfile::_jumpLegSegment(VisualMissionItem* fromItem, VisualMissionItem* toItem, int fromIndex, int toIndex)
{
    const QPair<int, int> legKey(fromIndex, toIndex);
    FlightPathSegment* segment = _jumpLegSegments.value(legKey, nullptr);

    if (!segment) {
        segment = new FlightPathSegment(FlightPathSegment::SegmentTypeGeneric, fromItem->exitCoordinate(), fromItem->amslExitAlt(), toItem->entryCoordinate(),
                                        toItem->amslEntryAlt(), true /* queryTerrainData */, this);
        connect(segment, &FlightPathSegment::amslTerrainHeightsChanged, this, &TerrainProfile::_updateSignal, Qt::QueuedConnection);
        _jumpLegSegments.insert(legKey, segment);
    } else {
        // Keep the cached leg in sync with edits to the items it connects
        segment->setCoordinate1(fromItem->exitCoordinate());
        segment->setCoordinate2(toItem->entryCoordinate());
        segment->setCoord1AMSLAlt(fromItem->amslExitAlt());
        segment->setCoord2AMSLAlt(toItem->amslEntryAlt());
    }

    return segment;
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
