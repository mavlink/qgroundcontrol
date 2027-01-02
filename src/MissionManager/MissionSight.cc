#include "MissionSight.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

#include <QtCore/QThreadPool>
#include <QtCore/QtMath>

#include "BackgroundJob.h"
#include "FlightPathSegment.h"
#include "MissionController.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SimpleMissionItem.h"
#include "TerrainElevation.h"
#include "TerrainProfile.h"

QGC_LOGGING_CATEGORY(MissionSightLog, "Plan.MissionSight")

namespace {

/// Where an item of a mission has the vehicle fly to. Invalid if it does not.
QGeoCoordinate placeFlownTo(const VisualMissionItem& item, const QGeoCoordinate& home)
{
    const auto* const simpleItem = qobject_cast<const SimpleMissionItem*>(&item);
    if (simpleItem && (simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH)) {
        return home;
    }
    return (item.specifiesCoordinate() && !item.isStandaloneCoordinate()) ? item.entryCoordinate() : QGeoCoordinate();
}

/// The length of the ways that the jumps of a mission fly, meters: each from the last place before the jump to the first
/// one from its target on. The mission has no legs for them.
double jumpedLength(const QmlObjectListModel& visualItems, const QGeoCoordinate& home)
{
    double length = 0;
    for (int i = 1; i < visualItems.count(); i++) {
        const auto* const jump = visualItems.value<SimpleMissionItem*>(i);
        if (jump && (jump->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH)) {
            break;
        }
        if (!jump || (jump->mavCommand() != MAV_CMD_DO_JUMP) || (jump->missionItem().param2() == 0)) {
            continue;
        }

        QGeoCoordinate from;
        for (int before = i - 1; (before > 0) && !from.isValid(); before--) {
            const auto* const item = visualItems.value<VisualMissionItem*>(before);
            from = placeFlownTo(*item, home).isValid() ? item->exitCoordinate() : QGeoCoordinate();
        }
        QGeoCoordinate to;
        for (int target = 1; (target < visualItems.count()) && !to.isValid(); target++) {
            const auto* const item = visualItems.value<VisualMissionItem*>(target);
            to = (item->lastSequenceNumber() >= jump->missionItem().param1()) ? placeFlownTo(*item, home) : QGeoCoordinate();
        }
        length += from.distanceTo(to);
    }
    return length;
}

/// The distance between the points at which a flight path is checked: that between the heights of the terrain, or more
/// on a mission so long that it would take too many of them. Every leg has a point at both ends besides.
double sightPointSpacing(double missionLength)
{
    constexpr double kMaxPoints = 1000;
    return std::max(TerrainElevation::kPathSpacingMeters, missionLength / kMaxPoints);
}

/// The length of the way from one point of a flight path to the next, meters. The distances of the terrain profile leave
/// out what goes up and down, and a descent on the spot has none.
/// @param distance the one of the terrain profile
double flownLength(const QGeoCoordinate& from, const QGeoCoordinate& to, double distance)
{
    const double climb = to.altitude() - from.altitude();
    return qIsNaN(climb) ? distance : std::hypot(distance, climb);
}

/// The point at a fraction of the way from one point of a flight path to the next
QGeoCoordinate sightPointBetween(const QGeoCoordinate& from, const QGeoCoordinate& to, double fraction)
{
    QGeoCoordinate point = from.atDistanceAndAzimuth(from.distanceTo(to) * fraction, from.azimuthTo(to));
    point.setAltitude(std::lerp(from.altitude(), to.altitude(), fraction));
    return point;
}

/// How far a point is below the altitude up to which it counts as hidden, meters
/// @param floor the lowest altitude in sight there
/// @return 0 or less if the point is in sight, NaN if one of the two altitudes is not known
double hiddenDepth(const QGeoCoordinate& point, double floor)
{
    return floor - point.altitude() - MissionSight::kMinHiddenDepthMeters;
}

/// A point of a hidden stretch of the flight path
struct HiddenSightPoint
{
    QGeoCoordinate coordinate = {};  ///< invalid between two stretches
    double distance = 0;             ///< along the mission, meters
    double depth = 0;                ///< see hiddenDepth
    bool mustKeep = false;           ///< one end of a stretch, or between two of them
};

/// The map draws a straight line in its own projection from one point to the next. Up to this distance it is no more
/// than a few meters beside a straight leg.
constexpr double kMaxStraightSightMeters = 10000;

/// Thins a line of the terrain profile chart, which takes some microseconds of the main thread to draw for each point.
/// Keeps the most important point of each group, and all that must be kept.
/// @param mustKeep whether the point at an index must be kept
/// @param lessImportant whether the point at one index is less important than that at another
/// @return the indices of the points that are kept
template <typename MustKeep, typename LessImportant>
QList<qsizetype> thinnedChartLine(qsizetype count, MustKeep mustKeep, LessImportant lessImportant)
{
    constexpr qsizetype kMaxGroups = 98;
    const qsizetype groupSize = (count + kMaxGroups - 1) / kMaxGroups;
    QList<qsizetype> kept;
    qsizetype best = -1;
    qsizetype grouped = 0;
    const auto closeGroup = [&kept, &best, &grouped]() {
        if (best >= 0) {
            kept.append(best);
        }
        best = -1;
        grouped = 0;
    };
    for (qsizetype i = 0; i < count; i++) {
        if (mustKeep(i)) {
            closeGroup();
            kept.append(i);
            continue;
        }
        if ((best < 0) || lessImportant(best, i)) {
            best = i;
        }
        grouped++;
        if (grouped >= groupSize) {
            closeGroup();
        }
    }
    closeGroup();
    return kept;
}

/// The hidden stretches in the terrain profile chart
QList<QPointF> hiddenChartLine(const QList<HiddenSightPoint>& hidden)
{
    const auto mustKeep = [&hidden](qsizetype i) { return hidden[i].mustKeep; };
    const auto lessDeep = [&hidden](qsizetype a, qsizetype b) { return hidden[a].depth < hidden[b].depth; };
    QList<QPointF> line;
    const auto indices = thinnedChartLine(hidden.count(), mustKeep, lessDeep);
    for (const qsizetype i : indices) {
        line.append(QPointF(hidden[i].distance, hidden[i].coordinate.altitude()));
    }
    return line;
}

}  // namespace

MissionSight::MissionSight(QObject* parent)
    : QObject(parent)
{
    // Longer than a check without downloads takes, so that nothing flickers while a waypoint is dragged
    _oldResultTimer.setInterval(1000);
    _oldResultTimer.setSingleShot(true);
    (void) connect(&_oldResultTimer, &QTimer::timeout, this, [this]() { _setCheck(Check()); });
}

MissionSight::~MissionSight() = default;

MissionController* MissionSight::missionController() const
{
    return _missionController;
}

void MissionSight::setMissionController(MissionController* missionController)
{
    if (missionController == _missionController) {
        return;
    }
    if (_missionController) {
        if (TerrainProfile* const profile = _missionController->terrainProfile()) {
            (void) disconnect(profile, nullptr, this, nullptr);
        }
        (void) disconnect(_missionController, nullptr, this, nullptr);
    }
    _missionController = missionController;
    _waitingForProfile = false;
    if (_missionController) {
        (void) connect(_missionController, &MissionController::visualItemsReset, this, [this]() {
            // TerrainProfile rebuilds its legs on a timer. Drop the old plan immediately and wait for the new legs.
            _waitingForProfile = _missionController->terrainProfile() != nullptr;
            setObserver({});
            _startOver();
        });
        (void) connect(_missionController, &MissionController::terrainProfileChanged, this, &MissionSight::_connectProfile);
        (void) connect(_missionController, &MissionController::plannedHomePositionChanged, this, [this]() {
            if (_observer.isValid()) {
                _observerMoved();
            } else {
                emit observerPositionChanged();
            }
            _missionChanged();
        });
        _connectProfile();
        // The only one that comes when the target or the repeats of a jump are edited
        (void) connect(_missionController, &MissionController::dirtyChanged, this, &MissionSight::_missionChanged);
        (void) connect(_missionController, &QObject::destroyed, this, [this]() {
            _waitingForProfile = false;
            setObserver({});
            emit missionControllerChanged();
            _startOver();
        });
    }
    setObserver({});
    emit missionControllerChanged();
    emit observerPositionChanged();
    _startOver();
}

void MissionSight::setEnabled(bool enabled)
{
    if (_enabled == enabled) {
        return;
    }
    _enabled = enabled;
    if (enabled) {
        (void) connect(TerrainElevation::instance(), &TerrainElevation::missingTileLoaded, this, &MissionSight::_checkAgain);
    } else {
        (void) disconnect(TerrainElevation::instance(), nullptr, this, nullptr);
    }
    emit enabledChanged();
    _startOver();
}

QGeoCoordinate MissionSight::observerPosition() const
{
    return (_observer.isValid() || !_missionController) ? _observer : _missionController->plannedHomePosition();
}

void MissionSight::setObserver(const QGeoCoordinate& observer)
{
    // A ground pick can carry an altitude. Both ends of the sight line use the same elevation model.
    const QGeoCoordinate position(observer.latitude(), observer.longitude());
    if (_observer == position) {
        return;
    }
    _observer = position;
    _observerMoved();
    emit observerChanged();
    emit observerPositionChanged();
}

void MissionSight::_observerMoved()
{
    ++_observerRevision;
    _checkRequest.cancel();
    _setCheck(Check());
    _checkAgain();
}

void MissionSight::setObserverHeight(double observerHeight)
{
    if (_observerHeight == observerHeight) {
        return;
    }
    _observerHeight = observerHeight;
    emit observerHeightChanged();
    if (_observer.isValid()) {
        _observerMoved();
    } else {
        _checkAgain();
    }
}

void MissionSight::setUseObstacles(bool enabled)
{
    if (_useObstacles == enabled) {
        return;
    }

    _useObstacles = enabled;
    // Never present a terrain-only result as a check that includes buildings and trees.
    _startOver();
    emit useObstaclesChanged();
}

void MissionSight::setObstacleFolder(const QString& folder)
{
    if (_obstacleFolder == folder) {
        return;
    }

    _obstacleFolder = folder;
    if (_useObstacles) {
        _startOver();
    }
    emit obstacleFolderChanged();
}

bool MissionSight::busy() const
{
    return _enabled && (_flightPathStale || _checkStale || _checkRequest.isActive() || _checkJob);
}

void MissionSight::_connectProfile()
{
    if (TerrainProfile* const profile = _missionController->terrainProfile()) {
        (void) connect(profile, &TerrainProfile::profileChanged, this, [this]() {
            _waitingForProfile = false;
            _missionChanged();
        });
    }
}

void MissionSight::_startOver()
{
    _oldResultTimer.stop();
    _checkRequest.cancel();
    if (_checkJob) {
        _checkJob->cancel();
        _checkJob = nullptr;
    }
    _flightPath = FlightPath();
    _flightPathStale = true;
    _setCheck(Check());
    _checkAgain();
}

void MissionSight::_missionChanged()
{
    _flightPathStale = true;
    _scheduleUpdate();
}

void MissionSight::_checkAgain()
{
    _checkStale = true;
    _scheduleUpdate();
}

void MissionSight::_scheduleUpdate()
{
    if (!_enabled || _updateScheduled) {
        return;
    }
    _updateScheduled = true;
    (void) QMetaObject::invokeMethod(this, &MissionSight::_update, Qt::QueuedConnection);
}

void MissionSight::_update()
{
    _updateScheduled = false;
    if (!_enabled || _waitingForProfile) {
        return;
    }

    if (_flightPathStale) {
        _flightPathStale = false;
        const FlightPath before = std::exchange(_flightPath, _readFlightPath());
        // Much of what changes in a mission is not its path, such as a speed or the terrain under a leg
        const bool pathMoved = (before.links != _flightPath.links) || (before.points != _flightPath.points) || (before.unknownLength != _flightPath.unknownLength);
        _checkStale |= pathMoved || (before.home != _flightPath.home);
    }
    if (_checkStale && !_checkJob) {
        _startCheck();
    }

    if (!busy()) {
        _oldResultTimer.stop();
    } else if (!_oldResultTimer.isActive()) {
        _oldResultTimer.start();
    }
}

void MissionSight::_startCheck()
{
    _checkStale = false;
    _checkRequest.cancel();

    const TerrainSight::Observer observer{.coordinate = observerPosition(), .height = _observerHeight};
    if ((_flightPath.points.isEmpty() && (_flightPath.length <= 0)) || !observer.coordinate.isValid()) {
        _setCheck(Check{.status = Status::NoMission});
        return;
    }
    // The extra ray to Home never contributes to the length, profile or climb of the mission.
    QList<QGeoCoordinate> targets = _flightPath.points;
    if (_observer.isValid() && _flightPath.home.isValid()) {
        targets.append(_flightPath.home);
    }
    auto tiles = TerrainSight::tilesForSightFloors(observer, targets);
    if (tiles && (tiles->keys.count() > TerrainSight::kMaxTiles) && (targets.size() > _flightPath.points.size())) {
        // A distant Home should not prevent a check of a route close to the observer.
        targets = _flightPath.points;
        tiles = TerrainSight::tilesForSightFloors(observer, targets);
    }
    if (!tiles) {
        _setCheck(Check{.status = Status::NoTerrain});
        return;
    }
    if (tiles->keys.count() > TerrainSight::kMaxTiles) {
        _setCheck(Check{.status = Status::TooLarge});
        return;
    }

    if (_useObstacles && _obstacleFolder.isEmpty()) {
        _setCheck(Check{.status = Status::NoTerrain});
        return;
    }

    const auto tilesLoaded = [this, observer, targets, path = _flightPath, tileRect = tiles->tileRect, tileCount = tiles->keys.count()](const TerrainTiles& result) {
        qCDebug(MissionSightLog) << "points:" << path.points.count() << "length without points:" << path.unknownLength << "tiles asked for:" << tileCount
                                 << "tiles there:" << result.tiles.count();
        _checkJob = BackgroundJob::start(
            this, QThreadPool::globalInstance(),
            [observer, targets, path, tileRect, tiles = result.tiles, folder = _useObstacles ? _obstacleFolder : QString()](BackgroundJob::Control& control) {
                const auto cancelled = [&control]() { return control.isCancelled(); };
                TerrainSight::TerrainBlock block(tileRect, tiles);
                if (!folder.isEmpty()) {
                    block.loadObstacles(folder, cancelled);
                }
                const QList<double> floors = TerrainSight::sightFloors(block, observer, targets, cancelled);
                if (control.isCancelled()) {
                    return Check();
                }
                Check check = _checkPath(path, block, floors);
                if (floors.size() > path.points.size()) {
                    const auto home = TerrainSight::pixelFor(path.home, block.middleX());
                    const double ground = home ? block.sightHeight(*home, TerrainSight::TerrainBlock::Surface::ObserverGround) : qQNaN();
                    if (std::isfinite(ground) && std::isfinite(floors.last())) {
                        const double depth = floors.last() - ground;
                        check.homeVisibility = depth > kMinHiddenDepthMeters ? HomeVisibility::Blocked : HomeVisibility::InSight;
                    }
                }
                return check;
            },
            [this, revision = _observerRevision](const Check& check) {
                _checkJob = nullptr;
                if (revision != _observerRevision) {
                    // The pin, its height or the launch position changed while the worker ran.
                    _scheduleUpdate();
                    return;
                }
                // If the path changed during this check, _update gives the result at most one second on screen.
                _oldResultTimer.stop();
                _setCheck(check);
                _scheduleUpdate();
            });
    };
    _checkRequest = TerrainElevation::instance()->requestTiles(tiles->keys, this, tilesLoaded);
}

void MissionSight::_setCheck(const Check& check)
{
    const bool changed = (check.status != Status::Off) || (_check.status != Status::Off);
    _check = check;
    if (changed) {
        qCDebug(MissionSightLog) << "status:" << check.status << "hidden:" << check.hiddenFraction << "not checked:" << check.uncheckedFraction;
        emit resultChanged();
    }
}

MissionSight::FlightPath MissionSight::_readFlightPath() const
{
    FlightPath path;
    const TerrainProfile* const profile = _missionController ? _missionController->terrainProfile() : nullptr;
    if (!profile || !profile->clearanceSupported() || !_missionController->visualItems()) {
        return path;
    }

    path.home = _missionController->plannedHomePosition();
    path.length = profile->totalDistance();
    path.unknownLength = jumpedLength(*_missionController->visualItems(), path.home);

    // Keep the profile's horizontal positions even through a gap or a vertical leg. Only the hidden share
    // and the length flown include changes in altitude.
    for (const TerrainProfile::Leg& leg : profile->legs()) {
        const FlightPathSegment* const segment = leg.segment;
        if (!segment || leg.samples.isEmpty() || !segment->coordinate1().isValid() || !segment->coordinate2().isValid()) {
            path.unknownLength += leg.length;
            continue;
        }
        // The profile updates on a timer. Read both ends and the intermediate points from the same live segment.
        const bool terrainFrame = segment->segmentType() == FlightPathSegment::SegmentTypeTerrainFrame;
        const bool missing = terrainFrame && (leg.length > 0) && (segment->terrainQueryPending() || (segment->amslTerrainHeights().count() < 2));
        QGeoCoordinate start = segment->coordinate1();
        QGeoCoordinate end = segment->coordinate2();
        start.setAltitude(missing ? qQNaN() : segment->coord1AMSLAlt());
        end.setAltitude(missing ? qQNaN() : segment->coord2AMSLAlt());
        if (path.points.isEmpty() || (path.points.last() != start) || (path.links.last().distance != leg.begin)) {
            path.points.append(start);
            path.links.append(FlightPath::Link{.distance = leg.begin});
        }

        // The leg to a landing pattern ends in the air. Only the leg that reaches the ground has a hit exclusion.
        const bool grounded = (start == path.home) || (end == path.home) || (leg.hitIgnoreEnd > 0);
        const bool straight = !terrainFrame && segment->splinePath().isEmpty();
        const int steps = std::max(1, qCeil(leg.length / sightPointSpacing(path.length)));
        for (int i = 1; i <= steps; i++) {
            const bool atEnd = i == steps;
            const double along = atEnd ? leg.length : (leg.length * i / steps);
            path.points.append(atEnd ? end : segment->pointAtDistance(along));
            path.links.append(FlightPath::Link{.distance = leg.begin + along, .connected = true, .grounded = grounded, .straight = straight && !atEnd});
        }
    }
    return path;
}

MissionSight::Check MissionSight::_checkPath(const FlightPath& path, const TerrainSight::TerrainBlock& block, const QList<double>& floors)
{
    const qsizetype count = path.points.count();
    const auto depthAt = [&path, &floors](qsizetype i) { return hiddenDepth(path.points[i], floors[i]); };
    // Whether the way to a point from the one before it can be checked
    const auto isChecked = [&path, &depthAt, count](qsizetype i) { return (i < count) && path.links[i].connected && !qIsNaN(depthAt(i - 1)) && !qIsNaN(depthAt(i)); };

    Check check{.status = Status::Ready};
    double hiddenLength = 0;
    double checkedLength = 0;
    double uncheckedLength = path.unknownLength;
    QList<HiddenSightPoint> hidden;
    bool inStretch = false;
    for (qsizetype i = 1; i < count; i++) {
        const FlightPath::Link& link = path.links[i];
        const QGeoCoordinate& before = path.points[i - 1];
        const QGeoCoordinate& point = path.points[i];
        const double distance = path.links[i - 1].distance;
        const double length = link.distance - distance;
        const double flown = flownLength(before, point, length);
        if (!isChecked(i)) {
            uncheckedLength += link.connected ? flown : 0;
            inStretch = false;
            continue;
        }
        checkedLength += flown;

        const double depthBefore = depthAt(i - 1);
        const double depth = depthAt(i);
        if ((depthBefore <= 0) && (depth <= 0)) {
            inStretch = false;
            continue;
        }

        // Interpolate a crossing only if the endpoints are on opposite sides of the visibility boundary.
        double hiddenFrom = 0;
        double hiddenTo = 1;
        if (depthBefore <= 0) {
            hiddenFrom = depthBefore / (depthBefore - depth);
        } else if (depth <= 0) {
            hiddenTo = depthBefore / (depthBefore - depth);
        }
        hiddenLength += flown * (hiddenTo - hiddenFrom);
        if (!inStretch) {
            const HiddenSightPoint start{.coordinate = sightPointBetween(before, point, hiddenFrom), .distance = distance + (length * hiddenFrom), .mustKeep = true};
            if (!hidden.isEmpty()) {
                hidden.append(HiddenSightPoint{.distance = start.distance, .mustKeep = true});
            }
            hidden.append(start);
        }
        inStretch = depth > 0;
        const bool stretchEnds = !inStretch || !isChecked(i + 1);
        if (stretchEnds || !link.straight || ((link.distance - hidden.last().distance) >= kMaxStraightSightMeters)) {
            hidden.append(
                HiddenSightPoint{.coordinate = sightPointBetween(before, point, hiddenTo), .distance = distance + (length * hiddenTo), .depth = depth, .mustKeep = stretchEnds});
        }

        for (const qsizetype end : {i - 1, i}) {
            if ((depthAt(end) > 0) && !link.grounded) {
                check.climbNeeded = std::max(check.climbNeeded, floors[end] - path.points[end].altitude());
                check.maxSightAltitude = std::fmax(check.maxSightAltitude, floors[end]);
            }
        }
    }
    if (checkedLength <= 0) {
        return Check{.status = (uncheckedLength > 0) ? Status::NoTerrain : Status::NoMission};
    }
    // Of the whole mission, so that the hidden share is right as "at least" where not all of it could be checked
    const double missionLength = checkedLength + uncheckedLength;
    check.hiddenDistance = hiddenLength;
    check.hiddenFraction = hiddenLength / missionLength;
    check.uncheckedFraction = uncheckedLength / missionLength;
    check.hiddenProfile = hiddenChartLine(hidden);
    for (const HiddenSightPoint& point : std::as_const(hidden)) {
        check.hiddenPath.append(QVariant::fromValue(point.coordinate));
    }
    _addShadow(check, path, block, floors);
    return check;
}

void MissionSight::_addShadow(Check& check, const FlightPath& path, const TerrainSight::TerrainBlock& block, const QList<double>& floors)
{
    QList<double> grounds;
    grounds.reserve(path.points.count());
    for (const QGeoCoordinate& point : path.points) {
        const std::optional<QPointF> pixel = TerrainSight::pixelFor(point);
        grounds.append(pixel ? block.heightAt(*pixel) : qQNaN());
    }

    // Where the terrain is not known the profile goes on at the last height that is, and hides nothing
    const auto firstKnown = std::ranges::find_if(grounds, [](double height) { return !qIsNaN(height); });
    double ground = (firstKnown != grounds.cend()) ? *firstKnown : 0;

    struct ProfilePoint
    {
        double distance = 0;
        double ground = 0;
        double floor = 0;
        double hiddenBy = 0;  ///< how far the flight path is below the floor, where it counts as hidden
        bool gapBoundary = false;
    };

    QList<ProfilePoint> profile;
    profile.reserve(path.points.count());
    for (qsizetype i = 0; i < path.points.count(); i++) {
        const FlightPath::Link& link = path.links[i];
        const double previousGround = ground;
        ground = qIsNaN(grounds[i]) ? ground : grounds[i];
        const bool gapEdge = (i > 0) && (!link.connected || (qIsNaN(floors[i - 1]) != qIsNaN(floors[i])));
        if (gapEdge && (path.links[i - 1].distance < link.distance)) {
            // Close the shading at both ends of a gap. The two curves then coincide over the entire unchecked leg.
            profile.append(ProfilePoint{.distance = path.links[i - 1].distance, .ground = previousGround, .floor = previousGround, .gapBoundary = true});
            profile.append(ProfilePoint{.distance = link.distance, .ground = ground, .floor = ground, .gapBoundary = true});
        }
        profile.append(
            ProfilePoint{.distance = link.distance, .ground = ground, .floor = std::fmax(floors[i], ground), .hiddenBy = std::fmax(hiddenDepth(path.points[i], floors[i]), 0)});
    }

    // Where the flight path is hidden most, or else where the terrain hides most. So a hidden stretch is never lost, however
    // short, nor is the climb that it takes.
    const auto lessImportant = [&profile](qsizetype a, qsizetype b) {
        return std::pair(profile[a].hiddenBy, profile[a].floor - profile[a].ground) < std::pair(profile[b].hiddenBy, profile[b].floor - profile[b].ground);
    };
    const auto mustKeep = [&profile](qsizetype i) { return (i == 0) || (i == profile.count() - 1) || profile[i].gapBoundary; };
    const auto indices = thinnedChartLine(profile.count(), mustKeep, lessImportant);
    for (const qsizetype i : indices) {
        check.floorProfile.append(QPointF(profile[i].distance, profile[i].floor));
        check.groundProfile.append(QPointF(profile[i].distance, profile[i].ground));
    }
}
