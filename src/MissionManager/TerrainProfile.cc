#include "TerrainProfile.h"

#include <algorithm>
#include <utility>

#include <QtPositioning/QGeoCoordinate>

#include "ComplexMissionItem.h"
#include "Fact.h"
#include "FlightPathSegment.h"
#include "MissionController.h"
#include "PlanViewSettings.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(TerrainProfileLog, "Terrain.TerrainProfile")

namespace {

/// The item as a survey or another pattern, null for one which is a single point
const ComplexMissionItem* patternItem(const VisualMissionItem* item)
{
    const auto* const complexItem = qobject_cast<const ComplexMissionItem*>(item);
    return (complexItem && !complexItem->isSingleItem()) ? complexItem : nullptr;
}

QString waypointName(const VisualMissionItem* item)
{
    const QString abbreviation = patternItem(item) ? QString() : item->abbreviation();
    return abbreviation.isEmpty() ? QString::number(item->sequenceNumber()) : abbreviation;
}

/// For a leg straight up or down, whose samples are all at the same distance, the lowest one
TerrainClearance::Sample sampleAt(const TerrainClearance::Leg& leg, double legDistance)
{
    const QList<TerrainClearance::Sample>& samples = leg.samples;
    if (samples.count() < 2) {
        return {.distance = legDistance};
    }
    if (leg.length <= 0) {
        return *std::min_element(
            samples.cbegin(), samples.cend(), [](const TerrainClearance::Sample& a, const TerrainClearance::Sample& b) { return a.clearance() < b.clearance(); });
    }
    const auto next =
        std::lower_bound(samples.cbegin() + 1, samples.cend() - 1, legDistance, [](const TerrainClearance::Sample& sample, double distance) { return sample.distance < distance; });
    const TerrainClearance::Sample& to = *next;
    const TerrainClearance::Sample& from = *(next - 1);
    const double length = to.distance - from.distance;
    const double fraction = length > 0 ? std::clamp((legDistance - from.distance) / length, 0.0, 1.0) : 0.0;
    return {.distance = legDistance,
            .flightAlt = from.flightAlt + ((to.flightAlt - from.flightAlt) * fraction),
            .terrainAlt = from.terrainAlt + ((to.terrainAlt - from.terrainAlt) * fraction)};
}

/// Of a leg straight up or down, which has no part in distance and is marked as a whole
TerrainClearance::Level verticalLegLevel(const TerrainClearance::Leg& leg, double minimumClearance)
{
    const TerrainClearance::Result result = TerrainClearance::evaluate({leg}, minimumClearance);
    return result.places.isEmpty() ? TerrainClearance::Level::Clear : result.places.first().level;
}

QVariant pathPoint(const TerrainProfile::Leg& leg, double legDistance)
{
    QGeoCoordinate coordinate = leg.segment ? leg.segment->coordinateAtDistance(legDistance) : QGeoCoordinate();
    coordinate.setAltitude(sampleAt(leg, legDistance).flightAlt);
    return QVariant::fromValue(coordinate);
}

}  // namespace

TerrainProfile::TerrainProfile(MissionController* missionController, Vehicle* controllerVehicle)
    : QObject(missionController)
    , _missionController(missionController)
    , _controllerVehicle(controllerVehicle)
    , _minimumClearanceFact(SettingsManager::instance()->planViewSettings()->minimumTerrainClearance())
{
    _updateTimer.setSingleShot(true);
    _updateTimer.setInterval(kUpdateDelayMsecs);
    connect(&_updateTimer, &QTimer::timeout, this, &TerrainProfile::_update);

    connect(_missionController, &MissionController::recalcTerrainProfile, this, &TerrainProfile::_scheduleUpdate);
    connect(_missionController, &MissionController::visualItemsReset, this, &TerrainProfile::_scheduleUpdate);
    connect(_missionController, &MissionController::splinePathsChanged, this, &TerrainProfile::_scheduleUpdate);
    connect(_controllerVehicle, &Vehicle::vehicleTypeChanged, this, &TerrainProfile::_scheduleUpdate);
    connect(_minimumClearanceFact, &Fact::rawValueChanged, this, &TerrainProfile::_scheduleUpdate);

    _scheduleUpdate();
}

double TerrainProfile::minimumClearance() const
{
    return _minimumClearanceFact->rawValue().toDouble();
}

// Not restarted while it runs, so that the profile keeps up with a drag
void TerrainProfile::_scheduleUpdate()
{
    if (!_updateTimer.isActive()) {
        _updateTimer.start();
    }
}

void TerrainProfile::_update()
{
    _clearanceSupported = !_controllerVehicle->rover() && !_controllerVehicle->sub();
    _loading = false;
    _hasTerrain = false;
    _legs.clear();

    // Same route as MissionController::_recalcFlightPathSegments, which gave the items their segments
    QmlObjectListModel* const visualItems = _missionController->visualItems();
    QList<VisualMissionItem*> route;
    VisualMissionItem* const homeItem = visualItems->value<VisualMissionItem*>(0);
    const VisualMissionItem* climbItem = nullptr;
    for (int i = 0; i < visualItems->count(); i++) {
        VisualMissionItem* const item = visualItems->value<VisualMissionItem*>(i);
        const SimpleMissionItem* const simpleItem = qobject_cast<SimpleMissionItem*>(item);
        if (simpleItem && (simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH)) {
            break;
        }
        const ComplexMissionItem* const complexItem = qobject_cast<ComplexMissionItem*>(item);
        if (complexItem && complexItem->isIncomplete()) {
            continue;
        }
        if ((i == 0) ? (item->simpleFlightPathSegment() != nullptr) : (item->specifiesCoordinate() && !item->isStandaloneCoordinate())) {
            route.append(item);
        } else if (item->isTakeoffItem() && (route.count() <= 1)) {
            climbItem = item;
        }
    }

    QVariantList waypoints;
    const auto addWaypoint = [&waypoints](const VisualMissionItem* item, double begin, double end) {
        const ComplexMissionItem* const pattern = patternItem(item);
        const bool abbreviated = !pattern && !item->abbreviation().isEmpty();
        const QString name = waypointName(item);
        waypoints.append(QVariantMap{
            {QStringLiteral("sequenceNumber"), item->sequenceNumber()},
            {QStringLiteral("lastSequenceNumber"), item->lastSequenceNumber()},
            {QStringLiteral("begin"), begin},
            {QStringLiteral("end"), end},
            {QStringLiteral("label"), abbreviated ? name.left(1) : name},
            {QStringLiteral("patternName"), pattern ? pattern->patternName() : QString()},
            {QStringLiteral("takeoff"), item->isTakeoffItem()}});
    };

    if (climbItem) {
        addWaypoint(climbItem, 0, 0);
    }
    for (qsizetype i = 0; i < route.count(); i++) {
        VisualMissionItem* const item = route[i];
        const double begin = totalDistance();
        _addPatternLegs(item);
        addWaypoint(item, begin, totalDistance());
        if (FlightPathSegment* const segment = item->simpleFlightPathSegment()) {
            const bool returnToHome = i == route.count() - 1;
            _addLeg(segment, item, returnToHome ? homeItem : route[i + 1], returnToHome);
        }
    }

    _result = TerrainClearance::evaluate(QList<TerrainClearance::Leg>(_legs.cbegin(), _legs.cend()), minimumClearance());
    qCDebug(TerrainProfileLog) << "legs:" << _legs.count() << "places:" << _result.places.count() << "lowest:" << _result.lowest << "missingDistance:" << _result.missingDistance()
                               << "loading:" << _loading;
    _places = _sortedPlaces();
    _patternLowPath = _patternPath(TerrainClearance::Level::Low);
    _patternHitPath = _patternPath(TerrainClearance::Level::Hit);

    if (waypoints != _waypoints) {
        _waypoints = waypoints;
        emit waypointsChanged();
    }
    emit profileChanged();
}

void TerrainProfile::_addLeg(FlightPathSegment* segment, const VisualMissionItem* fromItem, const VisualMissionItem* toItem, bool returnToHome)
{
    Leg leg;
    leg.segment = segment;
    leg.fromItem = fromItem;
    leg.location = tr("between %1 and %2").arg(waypointName(fromItem), waypointName(toItem));
    FlightPathSegment::SegmentType type = segment->segmentType();
    const bool leavesHome = fromItem == _missionController->visualItems()->get(0);
    if (leavesHome && _controllerVehicle->fixedWing()) {
        // With a takeoff which has no coordinate (ArduPilot) the climb from the ground is part of the first leg
        type = FlightPathSegment::SegmentTypeTakeoff;
    } else if ((type == FlightPathSegment::SegmentTypeLand) && !toItem->isSimpleItem()) {
        // A landing pattern is arrived at in the air. Its own legs go down to the ground.
        type = FlightPathSegment::SegmentTypeGeneric;
    }
    // The vehicle chooses the way it returns to launch, so the leg only stands for it
    _appendLeg(leg, type, !returnToHome);
}

void TerrainProfile::_addPatternLegs(VisualMissionItem* item)
{
    auto* const complexItem = qobject_cast<ComplexMissionItem*>(item);
    if (!complexItem) {
        return;
    }

    Leg leg;
    leg.fromItem = item;
    leg.insidePattern = true;
    leg.location = tr("in %1").arg(complexItem->patternName());

    const QmlObjectListModel* const segments = complexItem->flightPathSegments();
    if (segments->count() == 0) {
        leg.length = complexItem->complexDistance();
        if (leg.length > 0) {
            _appendLeg(leg, FlightPathSegment::SegmentTypeGeneric);
        }
        return;
    }
    for (int i = 0; i < segments->count(); i++) {
        leg.segment = segments->value<FlightPathSegment*>(i);
        _appendLeg(leg, leg.segment->segmentType());
    }
}

void TerrainProfile::_appendLeg(Leg leg, FlightPathSegment::SegmentType type, bool checked)
{
    if (leg.segment) {
        static_cast<TerrainClearance::Leg&>(leg) = leg.segment->clearanceLeg(type);
        _loading |= leg.segment->terrainQueryPending();
    }
    leg.begin = totalDistance();
    for (TerrainClearance::Sample& sample : leg.samples) {
        _hasTerrain |= !qIsNaN(sample.terrainAlt);
        if (_controllerVehicle->rover()) {
            sample.flightAlt = qQNaN();
        }
    }
    leg.checkMinimum &= checked && _clearanceSupported;
    leg.checkHits &= checked && _clearanceSupported;
    _legs.append(leg);
}

QVariantList TerrainProfile::_sortedPlaces() const
{
    QList<TerrainClearance::Place> places = _result.places;
    std::stable_sort(places.begin(), places.end(),
                     [](const TerrainClearance::Place& a, const TerrainClearance::Place& b) { return (a.level != b.level) ? (a.level > b.level) : (a.lowest < b.lowest); });

    QVariantList list;
    for (const TerrainClearance::Place& place : std::as_const(places)) {
        list.append(QVariantMap{
            {QStringLiteral("hit"), place.level == TerrainClearance::Level::Hit},
            {QStringLiteral("begin"), place.begin},
            {QStringLiteral("end"), place.end},
            {QStringLiteral("lowest"), place.lowest},
            {QStringLiteral("lowestDistance"), place.lowestDistance},
            {QStringLiteral("location"), _locationOf(place)}});
    }
    return list;
}

QVariantList TerrainProfile::missing() const
{
    QVariantList list;
    for (const TerrainClearance::Range& range : _result.missing) {
        list.append(QVariantMap{{QStringLiteral("begin"), range.begin}, {QStringLiteral("end"), range.end}});
    }
    return list;
}

QVariantMap TerrainProfile::lowest() const
{
    if (qIsNaN(_result.lowest)) {
        return {};
    }
    return {
        {QStringLiteral("lowest"), _result.lowest}, {QStringLiteral("lowestDistance"), _result.lowestDistance}, {QStringLiteral("location"), _locationAt(_result.lowestDistance)}};
}

const TerrainProfile::Leg* TerrainProfile::_legAt(double distance) const
{
    const auto reaches = [distance](const Leg& leg) { return (distance >= leg.begin) && (distance <= leg.end()); };
    const auto found = std::find_if(_legs.cbegin(), _legs.cend(), [&](const Leg& leg) { return reaches(leg) && (leg.length > 0); });
    if (found == _legs.cend()) {
        return nullptr;
    }

    // A leg straight up or down has no distance of its own. It is the one there if it gets lower than the legs it joins.
    constexpr double kTolerance = 0.1;
    const Leg* lowestLeg = &*found;
    double lowest = sampleAt(*found, distance - found->begin).clearance();
    for (const Leg& leg : _legs) {
        if ((leg.length > 0) || !leg.checkMinimum || !reaches(leg)) {
            continue;
        }
        const double clearance = sampleAt(leg, 0).clearance();
        if (clearance < (lowest - kTolerance)) {
            lowestLeg = &leg;
            lowest = clearance;
        }
    }
    return lowestLeg;
}

QString TerrainProfile::_locationOf(const TerrainClearance::Place& place) const
{
    // Where a leg meets a pattern the lowest point is on both. Named after the one which more of the place is in.
    constexpr double kTolerance = 1e-3;
    const VisualMissionItem* pattern = nullptr;
    for (const Leg& leg : _legs) {
        if (leg.insidePattern && (place.lowestDistance >= (leg.begin - kTolerance)) && (place.lowestDistance <= (leg.end() + kTolerance))) {
            pattern = leg.fromItem;
            break;
        }
    }

    double insidePattern = 0;
    QString patternLocation;
    for (const Leg& leg : _legs) {
        if (leg.insidePattern && (leg.fromItem == pattern)) {
            insidePattern += std::max(std::min(place.end, leg.end()) - std::max(place.begin, leg.begin), 0.0);
            patternLocation = leg.location;
        }
    }
    return (insidePattern > ((place.end - place.begin) / 2)) ? patternLocation : _locationAt(place.lowestDistance);
}

QString TerrainProfile::_locationAt(double distance) const
{
    const Leg* const leg = _legAt(distance);
    return leg ? leg->location : QString();
}

QVariantMap TerrainProfile::at(double distance) const
{
    const Leg* const leg = _legAt(distance);
    if (!leg) {
        return {};
    }
    const TerrainClearance::Sample sample = sampleAt(*leg, distance - leg->begin);
    return {{QStringLiteral("coordinate"), pathPoint(*leg, distance - leg->begin)},
            {QStringLiteral("flightAlt"), sample.flightAlt},
            {QStringLiteral("terrainAlt"), sample.terrainAlt},
            {QStringLiteral("clearance"), sample.clearance()},
            {QStringLiteral("checked"), leg->checked()}};
}

QVariantList TerrainProfile::legStretches(VisualMissionItem* fromItem) const
{
    const auto leg = std::find_if(_legs.cbegin(), _legs.cend(), [fromItem](const Leg& candidate) { return !candidate.insidePattern && (candidate.fromItem == fromItem); });
    QVariantList list;
    if (leg == _legs.cend()) {
        return list;
    }
    if (leg->length <= 0) {
        const TerrainClearance::Level level = verticalLegLevel(*leg, minimumClearance());
        if (level != TerrainClearance::Level::Clear) {
            list.append(QVariantMap{{QStringLiteral("begin"), 0.0}, {QStringLiteral("end"), 1.0}, {QStringLiteral("hit"), level == TerrainClearance::Level::Hit}});
        }
        return list;
    }
    for (const TerrainClearance::Stretch& stretch : _result.stretches) {
        const double begin = std::max(stretch.begin, leg->begin);
        const double end = std::min(stretch.end, leg->end());
        if (begin < end) {
            list.append(QVariantMap{{QStringLiteral("begin"), (begin - leg->begin) / leg->length},
                                    {QStringLiteral("end"), (end - leg->begin) / leg->length},
                                    {QStringLiteral("hit"), stretch.level == TerrainClearance::Level::Hit}});
        }
    }
    return list;
}

QVariantList TerrainProfile::_patternPath(TerrainClearance::Level level) const
{
    QVariantList path;
    const auto beginPiece = [&path] {
        if (!path.isEmpty()) {
            path.append(QVariant::fromValue(QGeoCoordinate()));
        }
    };
    for (const TerrainClearance::Stretch& stretch : _result.stretches) {
        if (stretch.level != level) {
            continue;
        }
        for (const Leg& leg : _legs) {
            const double begin = std::max(stretch.begin, leg.begin) - leg.begin;
            const double end = std::min(stretch.end, leg.end()) - leg.begin;
            if (!leg.insidePattern || (begin >= end)) {
                continue;
            }
            beginPiece();
            path.append(pathPoint(leg, begin));
            for (const TerrainClearance::Sample& sample : leg.samples) {
                if ((sample.distance > begin) && (sample.distance < end)) {
                    path.append(pathPoint(leg, sample.distance));
                }
            }
            path.append(pathPoint(leg, end));
        }
    }
    for (const Leg& leg : _legs) {
        if (!leg.insidePattern || !leg.segment || (leg.length > 0) || (verticalLegLevel(leg, minimumClearance()) != level)) {
            continue;
        }
        beginPiece();
        QGeoCoordinate coordinate = leg.segment->coordinateAtDistance(0);
        for (const TerrainClearance::Sample& sample : leg.samples) {
            coordinate.setAltitude(sample.flightAlt);
            path.append(QVariant::fromValue(coordinate));
        }
    }
    return path;
}
