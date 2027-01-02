#include "MissionSightTest.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThreadPool>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QVector2D>
#include <QtGui/QVector3D>
#include <QtTest/QSignalSpy>

#include "BackgroundJob.h"
#include "CorridorScanComplexItem.h"
#include "FixedWingLandingComplexItem.h"
#include "Fixtures/SightObstacleTile.h"
#include "MissionController.h"
#include "MissionSight.h"
#include "PlanMasterController.h"
#include "ProcessFixtures.h"
#include "QmlObjectListModel.h"
#include "SimpleMissionItem.h"
#include "StructureScanComplexItem.h"
#include "SurveyComplexItem.h"
#include "TerrainElevation.h"
#include "TerrainProfile.h"
#include "TerrainProfileChart.h"
#include "TerrainTest.h"
#include "UnitTestCoords.h"
#include "VTOLLandingComplexItem.h"

namespace {

/// The ground around the hill, with home on it
constexpr double kSightGround = UnitTestTerrainData::Flat10Region::amslElevation;
/// How far home is west of the center of the hill, and the leg behind the hill east of it
constexpr double kSightDistance = 1000;

/// Meters east and north of the center of the hill, on the ground around it
QGeoCoordinate fromHill(double east, double north)
{
    const QGeoCoordinate onParallel = TerrainTest::hillRegion().center().atDistanceAndAzimuth(std::abs(east), (east < 0) ? 270 : 90);
    QGeoCoordinate place = onParallel.atDistanceAndAzimuth(std::abs(north), (north < 0) ? 180 : 0);
    place.setAltitude(kSightGround);
    return place;
}

/// 200 m on each side, to the north and east of its corner
QList<QGeoCoordinate> squareAt(const QGeoCoordinate& corner)
{
    const QGeoCoordinate east = corner.atDistanceAndAzimuth(200, 90);
    return {corner, east, east.atDistanceAndAzimuth(200, 0), corner.atDistanceAndAzimuth(200, 0)};
}

/// The lowest altitude at which an eye sees a point past the hill, from geometry alone: the hill is the upper half of a
/// ball around its center at 0 m. The curvature of the earth, which is left out, makes a difference of 1 m at 5 km.
double lowestAltitudeInSight(const QPointF& eye, double eyeAltitude, const QPointF& point)
{
    const QVector3D from(static_cast<float>(eye.x()), static_cast<float>(eye.y()), static_cast<float>(eyeAltitude));
    double hidden = kSightGround;
    double inSight = 100000;
    while ((inSight - hidden) > 0.01) {
        const double altitude = (hidden + inSight) / 2;
        const QVector3D line = QVector3D(static_cast<float>(point.x()), static_cast<float>(point.y()), static_cast<float>(altitude)) - from;
        const float nearest = std::clamp(-QVector3D::dotProduct(from, line) / line.lengthSquared(), 0.0F, 1.0F);
        const bool hillBetween = (from + (line * nearest)).length() < UnitTestTerrainData::HillRegion::radiusMts;
        (hillBetween ? hidden : inSight) = altitude;
    }
    return inSight;
}

/// The lowest and the highest altitude of a line of the profile chart within some meters of a distance. The lowest is the
/// higher one if the line does not pass there.
std::pair<double, double> altitudesAt(const QList<QPointF>& line, double distance, double tolerance)
{
    std::pair<double, double> range(std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity());
    for (qsizetype i = 1; i < line.count(); i++) {
        const QPointF& from = line[i - 1];
        const QPointF& to = line[i];
        if (qIsNaN(from.y()) || qIsNaN(to.y()) || (distance < (from.x() - tolerance)) || (distance > (to.x() + tolerance))) {
            continue;
        }
        // A part straight up or down has no length: all of it is there
        const double length = to.x() - from.x();
        const double first = (length > 0) ? std::clamp((distance - tolerance - from.x()) / length, 0.0, 1.0) : 0.0;
        const double last = (length > 0) ? std::clamp((distance + tolerance - from.x()) / length, 0.0, 1.0) : 1.0;
        for (const double fraction : {first, last}) {
            const double altitude = std::lerp(from.y(), to.y(), fraction);
            range.first = std::min(range.first, altitude);
            range.second = std::max(range.second, altitude);
        }
    }
    return range;
}

}  // namespace

MissionSightTest::MissionSightTest() = default;
MissionSightTest::~MissionSightTest() = default;

void MissionSightTest::cleanup()
{
    _sight.reset();
    MissionControllerTestBase::cleanup();
}

void MissionSightTest::_startPlan(MAV_AUTOPILOT firmwareType, MAV_TYPE vehicleType)
{
    QVERIFY_NO_FAILURE(_initForVehicleType(firmwareType, vehicleType));
    _missionController->setHomePosition(fromHill(-kSightDistance, 0));
    _sight = std::make_unique<MissionSight>();
    _sight->setMissionController(_missionController);
}

SimpleMissionItem* MissionSightTest::_addWaypoint(const QGeoCoordinate& coordinate, double altitude, AltitudeFrame frame)
{
    auto* const waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(coordinate, -1));
    if (!waypoint) {
        QTest::qFail("The waypoint was not added", __FILE__, __LINE__);
        return nullptr;
    }
    waypoint->setAltitudeFrame(frame);
    waypoint->altitude()->setRawValue(altitude);
    return waypoint;
}

void MissionSightTest::_addLegBehindTheHill(double altitude, double length)
{
    (void) _addWaypoint(fromHill(kSightDistance, -length / 2), altitude);
    (void) _addWaypoint(fromHill(kSightDistance, length / 2), altitude);
}

void MissionSightTest::_waitForClimb(double climbNeeded)
{
    QTRY_VERIFY2_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready) && (std::abs(_sight->climbNeeded() - climbNeeded) < 2),
                              qPrintable(QStringLiteral("climb needed %1, expected %2").arg(_sight->climbNeeded()).arg(climbNeeded)), TestTimeout::mediumMs());
}

void MissionSightTest::_compareWithTheTerrainProfile(bool allIsKnown)
{
    QVERIFY(_missionController->visualItems()->count() > 1);
    // From far below the ground nothing is in sight, apart from what is straight above
    _sight->setObserverHeight(-100000);
    _sight->setEnabled(true);

    TerrainProfile* const profile = _missionController->terrainProfile();
    QVERIFY(profile);
    // Terrain queries can finish before the profile has sampled the updated waypoint altitudes.
    const auto profileReady = [profile, allIsKnown] {
        if (profile->loading() || (profile->totalDistance() <= 1000)) {
            return false;
        }
        for (const auto& leg : profile->legs()) {
            if (allIsKnown && leg.samples.isEmpty()) {
                return false;
            }
            for (const auto& sample : leg.samples) {
                if (!std::isfinite(sample.flightAlt) || (allIsKnown && !std::isfinite(sample.terrainAlt))) {
                    return false;
                }
            }
        }
        return true;
    };
    const auto bothEndTogether = [&] {
        const auto& floor = _sight->floorProfile();
        return !floor.isEmpty() && (std::abs(floor.last().x() - profile->totalDistance()) < 1);
    };
    QTRY_VERIFY2_WITH_TIMEOUT(
        !_sight->busy() && profileReady() && ((_sight->hiddenFraction() + _sight->uncheckedFraction()) > 0.99) && ((_sight->uncheckedFraction() == 0) == allIsKnown) &&
            bothEndTogether(),
        qPrintable(QStringLiteral("status %1, %2 hidden, %3 unchecked, profile length %4 m")
                       .arg(static_cast<int>(_sight->status()))
                       .arg(_sight->hiddenFraction())
                       .arg(_sight->uncheckedFraction())
                       .arg(profile->totalDistance())),
        TestTimeout::longMs());

    // Use exactly the samples the chart draws, including vertical segments and gaps between known legs.
    QList<QPointF> flight;
    QList<QPointF> terrain;
    for (const auto& leg : profile->legs()) {
        if (leg.samples.isEmpty()) {
            flight.append(QPointF(leg.begin, qQNaN()));
            terrain.append(QPointF(leg.begin, qQNaN()));
        }
        for (const auto& sample : leg.samples) {
            flight.append(QPointF(leg.begin + sample.distance, sample.flightAlt));
            terrain.append(QPointF(leg.begin + sample.distance, sample.terrainAlt));
        }
    }

    const auto& hidden = _sight->hiddenProfile();
    QVERIFY(hidden.count() > 2);
    QVERIFY(!flight.isEmpty());
    QCOMPARE_LT(std::abs(hidden.first().x() - flight.first().x()), 5.);
    QCOMPARE_LT(std::abs(hidden.last().x() - flight.last().x()), 5.);
    // Where a leg follows the terrain, the profile places its samples by a distance on the ellipsoid, up to 0.5% off
    constexpr double kPlacing = 20;
    for (const QPointF& point : hidden) {
        if (qIsNaN(point.y())) {
            continue;
        }
        const auto [lowest, highest] = altitudesAt(flight, point.x(), kPlacing);
        QVERIFY2((point.y() > (lowest - 1)) && (point.y() < (highest + 1)),
                 qPrintable(QStringLiteral("%1 m at %2 m, the profile has %3 to %4 m").arg(point.y()).arg(point.x()).arg(lowest).arg(highest)));
    }
    if (!allIsKnown) {
        return;
    }
    for (const QPointF& point : _sight->groundProfile()) {
        const auto [lowest, highest] = altitudesAt(terrain, point.x(), kPlacing);
        QVERIFY2((point.y() > (lowest - 1)) && (point.y() < (highest + 1)),
                 qPrintable(QStringLiteral("ground %1 m at %2 m, the profile has %3 to %4 m").arg(point.y()).arg(point.x()).arg(lowest).arg(highest)));
    }
}

void MissionSightTest::_testNothingHappensWhileOff()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QSignalSpy resultSpy(_sight.get(), &MissionSight::resultChanged);

    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setObserverHeight(3);
    // The mission has settled once its leg knows the terrain
    const QmlObjectListModel* const legs = _missionController->simpleFlightPathSegments();
    QTRY_VERIFY_WITH_TIMEOUT((legs->count() == 1) && !legs->value<FlightPathSegment*>(0)->amslTerrainHeights().isEmpty(), TestTimeout::mediumMs());
    QCoreApplication::processEvents();

    QVERIFY(_sight->findChildren<BackgroundJob*>().isEmpty());
    QCOMPARE(resultSpy.count(), 0);
    QVERIFY(!_sight->busy());
    QCOMPARE(_sight->status(), MissionSight::Status::Off);
    QVERIFY(qIsNaN(_sight->hiddenFraction()));
    QVERIFY(_sight->hiddenPath().isEmpty());
}

void MissionSightTest::_testObserverLeavesPlanAlone()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->hiddenFraction() > 0), TestTimeout::mediumMs());
    const QGeoCoordinate home = _missionController->plannedHomePosition();
    const QJsonDocument plan = _masterController->saveToJson();
    const double hidden = _sight->hiddenDistance();
    QCOMPARE(_sight->observerPosition(), home);

    // From across the ridge the whole route is visible but the launch point is hidden.
    _sight->setObserver(fromHill(kSightDistance + 500, 0));
    QTRY_COMPARE_WITH_TIMEOUT(_sight->homeVisibility(), MissionSight::HomeVisibility::Blocked, TestTimeout::mediumMs());
    QCOMPARE(_sight->hiddenFraction(), 0.);
    QCOMPARE(_sight->uncheckedFraction(), 0.);
    QCOMPARE(_missionController->plannedHomePosition(), home);
    QCOMPARE(_masterController->saveToJson(), plan);

    // Turning the display off keeps the pin. Returning to Home restores the check on the unchanged plan.
    const QGeoCoordinate pin = _sight->observerPosition();
    _sight->setEnabled(false);
    QCOMPARE(_sight->observerPosition(), pin);
    _sight->setEnabled(true);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->homeVisibility(), MissionSight::HomeVisibility::Blocked, TestTimeout::mediumMs());
    _sight->setObserver({});
    QTRY_COMPARE_WITH_TIMEOUT(_sight->hiddenDistance(), hidden, TestTimeout::mediumMs());

    _sight->setObserver(pin);
    _missionController->setHomePosition(fromHill(-kSightDistance, 500));
    QCOMPARE(_sight->observerPosition(), pin);
    _masterController->removeAll();
    QVERIFY(!_sight->observer().isValid());
    QVERIFY(_sight->hiddenPath().isEmpty());
}

void MissionSightTest::_testObserverKeepsLatestPosition()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->hiddenFraction() > 0), TestTimeout::mediumMs());
    TestFixtures::ThreadPoolBlocker blocker;
    QVERIFY(blocker.isBlocking());
    _sight->setObserver(fromHill(-kSightDistance, 10));
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->findChildren<BackgroundJob*>().isEmpty(), TestTimeout::mediumMs());

    // A blocked result from the wrong side of the hill must never appear at the new pin.
    _sight->setObserver(fromHill(kSightDistance + 500, 0));
    QSignalSpy results(_sight.get(), &MissionSight::resultChanged);
    blocker.release();
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::mediumMs());
    QCOMPARE(results.count(), 1);
    QCOMPARE(_sight->hiddenDistance(), 0.);
    QCOMPARE(_sight->homeVisibility(), MissionSight::HomeVisibility::Blocked);
}

void MissionSightTest::_testStationaryObserverRejectsOldHome_data()
{
    QTest::addColumn<bool>("moveHome");
    QTest::newRow("home moved") << true;
    QTest::newRow("mast height changed") << false;
}

void MissionSightTest::_testStationaryObserverRejectsOldHome()
{
    QFETCH(bool, moveHome);
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setObserver(fromHill(kSightDistance + 500, 0));
    _sight->setEnabled(true);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->homeVisibility(), MissionSight::HomeVisibility::Blocked, TestTimeout::mediumMs());

    TestFixtures::ThreadPoolBlocker blocker;
    QVERIFY(blocker.isBlocking());
    _sight->setObserverHeight(4);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->findChildren<BackgroundJob*>().isEmpty(), TestTimeout::mediumMs());
    if (moveHome) {
        _missionController->setHomePosition(fromHill(kSightDistance + 100, 0));
    } else {
        _sight->setObserverHeight(2000);
    }

    bool stale = false;
    QObject receiver;
    connect(_sight.get(), &MissionSight::resultChanged, &receiver, [this, &stale]() { stale |= _sight->homeVisibility() == MissionSight::HomeVisibility::Blocked; });
    blocker.release();
    QTRY_COMPARE_WITH_TIMEOUT(_sight->homeVisibility(), MissionSight::HomeVisibility::InSight, TestTimeout::mediumMs());
    QVERIFY(!stale);
}

void MissionSightTest::_testHomeCoverage_data()
{
    QTest::addColumn<QColor>("strip");
    QTest::addColumn<int>("visibility");
    QTest::addColumn<double>("eyeHeight");
    using Visibility = MissionSight::HomeVisibility;
    QTest::newRow("covered open ground") << QColor(0, 0, 0, 255) << static_cast<int>(Visibility::InSight) << 2.;
    QTest::newRow("trees") << QColor(20, 0, 2, 255) << static_cast<int>(Visibility::Blocked) << 2.;
    QTest::newRow("building") << QColor(0, 20, 0, 255) << static_cast<int>(Visibility::Blocked) << 2.;
    // A 35 m roof midway blocks the view from a 50 m mast to the ground but not to a second 50 m mast.
    QTest::newRow("high antenna, ground at Home") << QColor(0, 35, 0, 255) << static_cast<int>(Visibility::Blocked) << 50.;
    QTest::newRow("missing coverage") << QColor(0, 0, 0, 0) << static_cast<int>(Visibility::Unknown) << 2.;
}

void MissionSightTest::_testHomeCoverage()
{
    QFETCH(QColor, strip);
    QFETCH(int, visibility);
    QFETCH(double, eyeHeight);
    QVERIFY_NO_FAILURE(_startPlan());

    // Home, the observer and a 300 m leg on the same tile. Only the line to Home crosses the strip.
    QGeoCoordinate home = TerrainTest::flat10Region().center();
    home.setAltitude(kSightGround);
    _missionController->setHomePosition(home);
    const auto east = [&home](double distance) { return home.atDistanceAndAzimuth(distance, 90); };
    QVERIFY(_addWaypoint(east(800), 40, AltitudeFrame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(east(1100), 40, AltitudeFrame::AltitudeFrameAbsolute));
    QTemporaryDir data;
    QVERIFY(data.isValid());
    const auto tile = TerrainSample::at(home);
    const auto crossing = TerrainSight::pixelFor(east(300));
    QVERIFY(tile && crossing);
    QImage layer(TerrainTile::kSizePixels, TerrainTile::kSizePixels, QImage::Format_RGBA8888);
    layer.fill(Qt::black);
    const int column = qFloor(crossing->x()) % layer.width();
    for (int y = 0; y < layer.height(); ++y) {
        layer.setPixelColor(column, y, strip);
    }
    QVERIFY(TestFixtures::writeSightObstacleTile(QDir(data.path()), tile->tile(), layer));
    _sight->setObstacleFolder(data.path());
    _sight->setUseObstacles(true);
    _sight->setObserverHeight(eyeHeight);
    _sight->setObserver(east(600));
    _sight->setEnabled(true);

    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::mediumMs());
    QCOMPARE(static_cast<int>(_sight->homeVisibility()), visibility);
    QCOMPARE(_sight->hiddenFraction(), 0.);
    QCOMPARE(_sight->uncheckedFraction(), 0.);
    QCOMPARE(_sight->climbNeeded(), 0.);
}

void MissionSightTest::_testObserverAcrossTheAntimeridian()
{
    QVERIFY_NO_FAILURE(_startPlan());
    const QGeoCoordinate home(10, 179.995, 0);
    _missionController->setHomePosition(home);
    QVERIFY(_addWaypoint(home, 100));
    QVERIFY(_addWaypoint(QGeoCoordinate(10.01, 179.995), 100));
    _sight->setObserver(QGeoCoordinate(10, -179.995));
    _sight->setEnabled(true);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->homeVisibility(), MissionSight::HomeVisibility::InSight, TestTimeout::mediumMs());
    QCOMPARE(_sight->status(), MissionSight::Status::Ready);
}

void MissionSightTest::_testOfflineObstaclesAffectOnlySight_data()
{
    QTest::addColumn<QColor>("obstruction");
    QTest::newRow("trees") << QColor(25, 0, 0, 255);
    QTest::newRow("buildings") << QColor(0, 25, 0, 255);
}

void MissionSightTest::_testOfflineObstaclesAffectOnlySight()
{
    QFETCH(QColor, obstruction);

    // All three positions are on the same flat tile. A strip of trees or buildings is between Home and the two waypoints.
    QVERIFY_NO_FAILURE(_startPlan());
    QGeoCoordinate home = TerrainTest::flat10Region().center();
    home.setAltitude(kSightGround);
    _missionController->setHomePosition(home);
    const QGeoCoordinate start = home.atDistanceAndAzimuth(800, 90);
    const QGeoCoordinate end = home.atDistanceAndAzimuth(1100, 90);
    QVERIFY(_addWaypoint(start, 40, AltitudeFrame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(end, 40, AltitudeFrame::AltitudeFrameAbsolute));
    TerrainProfile* const profile = _missionController->terrainProfile();
    QVERIFY(profile);
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!profile->loading() && profile->hasTerrain() && !_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::longMs());
    QCOMPARE(_sight->hiddenFraction(), 0.);
    QCOMPARE(_sight->uncheckedFraction(), 0.);
    const QVariantMap middle = profile->at(150);
    QCOMPARE(middle.value(QStringLiteral("flightAlt")).toDouble(), 40.);
    QCOMPARE(middle.value(QStringLiteral("terrainAlt")).toDouble(), kSightGround);

    QTemporaryDir data;
    QVERIFY(data.isValid());
    const auto tile = TerrainSample::at(home);
    const auto obstacle = TerrainSight::pixelFor(home.atDistanceAndAzimuth(300, 90));
    QVERIFY(tile && obstacle);
    QImage layer(TerrainTile::kSizePixels, TerrainTile::kSizePixels, QImage::Format_RGBA8888);
    layer.fill(Qt::black);
    const int column = qFloor(obstacle->x()) % layer.width();
    for (int y = 0; y < layer.height(); ++y) {
        layer.setPixelColor(column, y, obstruction);
    }
    QVERIFY(TestFixtures::writeSightObstacleTile(QDir(data.path()), tile->tile(), layer));

    _sight->setObstacleFolder(data.path());
    _sight->setUseObstacles(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::longMs());
    QCOMPARE(_sight->hiddenFraction(), 1.);
    QCOMPARE(_sight->uncheckedFraction(), 0.);
    QCOMPARE_LT(std::abs(_sight->hiddenDistance() - 300.), 1.);
    QVERIFY(!_sight->hiddenPath().isEmpty());
    QCOMPARE(profile->at(150), middle);
    QVERIFY(profile->places().isEmpty());

    // The rest of the route crosses a column with no data. Shading must stop at the last checked sample.
    const auto gap = TerrainSight::pixelFor(home.atDistanceAndAzimuth(950, 90));
    QVERIFY(gap);
    const int gapColumn = qFloor(gap->x()) % layer.width();
    for (int y = 0; y < layer.height(); ++y) {
        layer.setPixelColor(gapColumn, y, Qt::transparent);
    }
    QTemporaryDir partial;
    QVERIFY(partial.isValid());
    QVERIFY(TestFixtures::writeSightObstacleTile(QDir(partial.path()), tile->tile(), layer));
    _sight->setObstacleFolder(partial.path());
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::longMs());
    QVERIFY((_sight->uncheckedFraction() > 0.) && (_sight->uncheckedFraction() < 1.));
    const double insideGap = _sight->hiddenDistance() + 1.;
    const auto ground = altitudesAt(_sight->groundProfile(), insideGap, 0);
    QVERIFY(std::isfinite(ground.first));
    QCOMPARE(altitudesAt(_sight->floorProfile(), insideGap, 0), ground);

    _sight->setUseObstacles(false);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::longMs());
    QCOMPARE(_sight->hiddenFraction(), 0.);
    QVERIFY(_sight->hiddenPath().isEmpty());
    QCOMPARE(profile->at(150), middle);
}

void MissionSightTest::_testMissingObstacleLayerClearsResult()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::Ready, TestTimeout::mediumMs());
    const double terrainOnly = _sight->hiddenFraction();
    QVERIFY(terrainOnly > 0);

    // Do not relabel a terrain-only result while the user selects a folder.
    _sight->setUseObstacles(true);
    QVERIFY(_sight->hiddenPath().isEmpty());
    QVERIFY(qIsNaN(_sight->hiddenFraction()));
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::NoTerrain, TestTimeout::mediumMs());
    QTemporaryDir empty;
    QVERIFY(empty.isValid());
    _sight->setObstacleFolder(empty.path());
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::NoTerrain, TestTimeout::mediumMs());
    QVERIFY(qIsNaN(_sight->hiddenFraction()));

    _sight->setUseObstacles(false);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::Ready, TestTimeout::mediumMs());
    QCOMPARE(_sight->hiddenFraction(), terrainOnly);
}

void MissionSightTest::_testNoFlightPath_data()
{
    QTest::addColumn<int>("waypointCount");
    QTest::addColumn<bool>("hasHome");

    QTest::newRow("empty mission") << 0 << true;
    QTest::newRow("one waypoint") << 1 << true;
    QTest::newRow("no home position") << 2 << false;
}

void MissionSightTest::_testNoFlightPath()
{
    QFETCH(int, waypointCount);
    QFETCH(bool, hasHome);

    QVERIFY_NO_FAILURE(_startPlan());
    for (int i = 0; i < waypointCount; i++) {
        QVERIFY(_addWaypoint(fromHill(kSightDistance, i * 1000), 100));
    }
    if (!hasHome) {
        // Last, as the first waypoint of a plan without a home position sets one
        _missionController->setHomePosition(QGeoCoordinate());
    }
    _sight->setEnabled(true);
    QVERIFY(_sight->busy());
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy(), TestTimeout::mediumMs());
    QCOMPARE(_sight->status(), MissionSight::Status::NoMission);
    QVERIFY(qIsNaN(_sight->hiddenFraction()));
}

void MissionSightTest::_testHillHidesAStretch_data()
{
    QTest::addColumn<AltitudeFrame>("frame");
    QTest::addColumn<double>("altitude");
    QTest::addColumn<QPointF>("home");  ///< meters east and north of the hill
    QTest::addColumn<double>("observerHeight");

    const QPointF home(-kSightDistance, 0);
    QTest::newRow("altitudes relative to home") << AltitudeFrame::AltitudeFrameRelative << 100.0 << home << 2.0;
    QTest::newRow("absolute altitudes") << AltitudeFrame::AltitudeFrameAbsolute << 100.0 + kSightGround << home << 2.0;
    QTest::newRow("altitudes calculated above terrain") << AltitudeFrame::AltitudeFrameCalcAboveTerrain << 100.0 << home << 2.0;
    QTest::newRow("altitudes that follow the terrain") << AltitudeFrame::AltitudeFrameTerrain << 100.0 << home << 2.0;
    QTest::newRow("antenna on a mast") << AltitudeFrame::AltitudeFrameRelative << 100.0 << home << 60.0;
    QTest::newRow("home elsewhere") << AltitudeFrame::AltitudeFrameRelative << 100.0 << QPointF(-800, 700) << 2.0;
}

void MissionSightTest::_testHillHidesAStretch()
{
    QFETCH(AltitudeFrame, frame);
    QFETCH(double, altitude);
    QFETCH(QPointF, home);
    QFETCH(double, observerHeight);

    QVERIFY_NO_FAILURE(_startPlan());
    _missionController->setHomePosition(fromHill(home.x(), home.y()));
    constexpr double kFrom = -1700;
    constexpr double kTo = 1300;
    constexpr double kAltitude = 100 + kSightGround;
    QVERIFY(_addWaypoint(fromHill(kSightDistance, kFrom), altitude, frame));
    QVERIFY(_addWaypoint(fromHill(kSightDistance, kTo), altitude, frame));
    _sight->setObserverHeight(observerHeight);
    _sight->setEnabled(true);

    // What the hill hides, meter by meter
    double hiddenDistance = 0;
    double highest = 0;
    for (double north = kFrom; north < kTo; north++) {
        const double lowest = lowestAltitudeInSight(home, kSightGround + observerHeight, QPointF(kSightDistance, north));
        if ((lowest - kAltitude) > MissionSight::kMinHiddenDepthMeters) {
            hiddenDistance++;
            highest = std::max(highest, lowest);
        }
    }
    QVERIFY(hiddenDistance > 500);

    // The two waypoint altitudes can arrive after the middle of the leg is already hidden.
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->uncheckedFraction() == 0.), TestTimeout::longMs());
    QVERIFY_NO_FAILURE(_waitForClimb(highest - kAltitude));
    QVERIFY2(std::abs(_sight->maxSightAltitude() - highest) < 2, qPrintable(QString::number(_sight->maxSightAltitude())));
    // The side of the hill is steep, and known to a pixel of the terrain. Its shadow at the path is twice as far off.
    QVERIFY2(std::abs(_sight->hiddenDistance() - hiddenDistance) < 60, qPrintable(QStringLiteral("%1, expected %2").arg(_sight->hiddenDistance()).arg(hiddenDistance)));
    QVERIFY(std::abs((_sight->hiddenFraction() * (kTo - kFrom)) - _sight->hiddenDistance()) < 1);
    QCOMPARE(_sight->uncheckedFraction(), 0.0);

    // On the map the stretch is one line along the leg, as long as the number says
    const QVariantList path = _sight->hiddenPath();
    QVERIFY(path.count() >= 2);
    double length = 0;
    for (qsizetype i = 0; i < path.count(); i++) {
        const QGeoCoordinate point = path[i].value<QGeoCoordinate>();
        QVERIFY(point.isValid());
        QVERIFY2(std::abs(point.altitude() - kAltitude) < 0.1, qPrintable(QString::number(point.altitude())));
        QVERIFY(std::abs(point.distanceTo(fromHill(kSightDistance, kFrom)) + point.distanceTo(fromHill(kSightDistance, kTo)) - (kTo - kFrom)) < 0.1);
        length += (i > 0) ? point.distanceTo(path[i - 1].value<QGeoCoordinate>()) : 0;
    }
    QVERIFY(std::abs(length - _sight->hiddenDistance()) < 1);
}

void MissionSightTest::_testHiddenPathFollowsTheMission_data()
{
    QTest::addColumn<MAV_CMD>("command");
    QTest::addColumn<AltitudeFrame>("frame");
    QTest::addColumn<QList<QPointF>>("waypoints");  ///< meters east and north of the hill
    QTest::addColumn<int>("maxPoints");

    QTest::newRow("long and straight") << MAV_CMD_NAV_WAYPOINT << AltitudeFrame::AltitudeFrameAbsolute << QList<QPointF>{{0, 2500}, {50000, 2500}} << 8;
    QTest::newRow("over the hill") << MAV_CMD_NAV_WAYPOINT << AltitudeFrame::AltitudeFrameTerrain << QList<QPointF>{{0, -1000}, {0, 1000}} << 110;
    QTest::newRow("spline") << MAV_CMD_NAV_SPLINE_WAYPOINT << AltitudeFrame::AltitudeFrameAbsolute << QList<QPointF>{{0, 1000}, {500, 1500}, {0, 2000}} << 110;
}

// The map draws straight lines between the points of the hidden path, in its own projection, and takes time for each
void MissionSightTest::_testHiddenPathFollowsTheMission()
{
    QFETCH(MAV_CMD, command);
    QFETCH(AltitudeFrame, frame);
    QFETCH(QList<QPointF>, waypoints);
    QFETCH(int, maxPoints);

    QVERIFY_NO_FAILURE(_startPlan());
    for (const QPointF& waypoint : std::as_const(waypoints)) {
        SimpleMissionItem* const item = _addWaypoint(fromHill(waypoint.x(), waypoint.y()), 300, frame);
        QVERIFY(item);
        item->setCommand(command);
    }
    // From below the ground nothing is in sight
    _sight->setObserverHeight(-1000);
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->hiddenFraction() == 1) && (_sight->uncheckedFraction() == 0), TestTimeout::mediumMs());

    const QVariantList path = _sight->hiddenPath();
    QVERIFY2((path.count() > 2) && (path.count() <= maxPoints), qPrintable(QString::number(path.count())));
    double length = 0;
    double longestLine = 0;
    for (qsizetype i = 1; i < path.count(); i++) {
        const QGeoCoordinate from = path[i - 1].value<QGeoCoordinate>();
        const QGeoCoordinate to = path[i].value<QGeoCoordinate>();
        length += std::hypot(from.distanceTo(to), to.altitude() - from.altitude());
        longestLine = std::max(longestLine, from.distanceTo(to));
    }
    QVERIFY2(longestLine < 10100, qPrintable(QString::number(longestLine)));
    // It would be shorter if it left out a bend
    QVERIFY2(std::abs(length - _sight->hiddenDistance()) < 1, qPrintable(QStringLiteral("%1, expected %2").arg(length).arg(_sight->hiddenDistance())));
}

// A descent on the spot has no length in the terrain profile, but takes the vehicle out of sight
void MissionSightTest::_testDescentOnTheSpotCounts()
{
    QVERIFY_NO_FAILURE(_startPlan());
    // In sight high over the hill, down behind it, and up again
    constexpr double kHigh = 2000;
    constexpr double kLow = 100;
    for (const double altitude : {kHigh, kLow, kHigh}) {
        QVERIFY(_addWaypoint(fromHill(kSightDistance, 0), altitude, AltitudeFrame::AltitudeFrameAbsolute));
    }
    _sight->setEnabled(true);

    const double inSight = lowestAltitudeInSight(QPointF(-kSightDistance, 0), kSightGround + 2, QPointF(kSightDistance, 0));
    QVERIFY_NO_FAILURE(_waitForClimb(inSight - kLow));
    const double hidden = 2 * (inSight - MissionSight::kMinHiddenDepthMeters - kLow);
    QVERIFY2(std::abs(_sight->hiddenDistance() - hidden) < 5, qPrintable(QStringLiteral("%1, expected %2").arg(_sight->hiddenDistance()).arg(hidden)));
    QVERIFY2(std::abs(_sight->hiddenFraction() - (hidden / (2 * (kHigh - kLow)))) < 0.01, qPrintable(QString::number(_sight->hiddenFraction())));
    // The mark on the map begins where the vehicle goes out of sight
    const double start = _sight->hiddenPath().first().value<QGeoCoordinate>().altitude();
    QVERIFY2(std::abs(start - inSight) < 3, qPrintable(QStringLiteral("%1, expected %2").arg(start).arg(inSight)));
}

void MissionSightTest::_testEndsOfTheStretches()
{
    QVERIFY_NO_FAILURE(_startPlan());
    // Level and straight away from the observer until the hill hides it, up beside the hill, down again and past behind it
    constexpr double kFrom = 519.5;  // the stretch begins in the middle between two checked points
    constexpr double kAltitude = 800;
    const QList<QVector3D> waypoints = {{kFrom, 0, kAltitude}, {3500, 0, kAltitude}, {3500, 3000, 3000}, {1000, 3000, 110}, {1000, -3000, 110}};
    for (const QVector3D& waypoint : waypoints) {
        QVERIFY(_addWaypoint(fromHill(waypoint.x(), waypoint.y()), waypoint.z(), AltitudeFrame::AltitudeFrameAbsolute));
    }
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && !_sight->hiddenPath().isEmpty(), TestTimeout::mediumMs());

    // On such a leg the lowest altitude in sight rises evenly, so the end of the stretch is known to a few meters, between
    // two of the points at which the path is checked
    double expected = kFrom;
    while ((lowestAltitudeInSight(QPointF(-kSightDistance, 0), kSightGround + 2, QPointF(expected, 0)) - kAltitude) < MissionSight::kMinHiddenDepthMeters) {
        expected += 0.5;
    }
    const QVariantList path = _sight->hiddenPath();
    const double start = kFrom + path.first().value<QGeoCoordinate>().distanceTo(fromHill(kFrom, 0));
    QVERIFY2(std::abs(start - expected) < 4, qPrintable(QStringLiteral("%1, expected %2").arg(start).arg(expected)));

    // The two stretches are parted, on the map and in the chart
    QCOMPARE(std::ranges::count_if(path, [](const QVariant& point) { return !point.value<QGeoCoordinate>().isValid(); }), 1);
    const auto& hiddenPoints = _sight->hiddenProfile();
    QCOMPARE(std::ranges::count_if(hiddenPoints, [](const QPointF& point) { return qIsNaN(point.y()); }), 1);
}

void MissionSightTest::_testClimbBringsAllInSight()
{
    QVERIFY_NO_FAILURE(_startPlan());
    constexpr double kAltitude = 100;
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(kAltitude));
    _sight->setEnabled(true);
    QVERIFY_NO_FAILURE(_waitForClimb(lowestAltitudeInSight(QPointF(-kSightDistance, 0), kSightGround + 2, QPointF(kSightDistance, 0)) - kSightGround - kAltitude));
    const double climb = _sight->climbNeeded();

    const auto climbTo = [this](double altitude) {
        for (const int index : {1, 2}) {
            _missionController->visualItems()->value<SimpleMissionItem*>(index)->altitude()->setRawValue(altitude);
        }
    };
    // Not quite enough
    climbTo(kAltitude + climb - 20);
    QTRY_VERIFY_WITH_TIMEOUT(std::abs(_sight->climbNeeded() - 20) < 0.1, TestTimeout::mediumMs());
    QVERIFY(_sight->hiddenFraction() > 0);

    // To within what the terrain data can tell
    climbTo(kAltitude + climb - (MissionSight::kMinHiddenDepthMeters / 2));
    QTRY_COMPARE_WITH_TIMEOUT(_sight->hiddenFraction(), 0.0, TestTimeout::mediumMs());
    QCOMPARE(_sight->climbNeeded(), 0.0);
    QCOMPARE(_sight->hiddenDistance(), 0.0);
    QVERIFY(qIsNaN(_sight->maxSightAltitude()));
    QVERIFY(_sight->hiddenPath().isEmpty());
}

void MissionSightTest::_testClimbLeavesOutTheGround_data()
{
    QTest::addColumn<MAV_TYPE>("vehicleType");
    QTest::addColumn<QList<int>>("commands");
    QTest::addColumn<bool>("climbHelps");

    QTest::newRow("landing") << MAV_TYPE_QUADROTOR << QList<int>{MAV_CMD_NAV_WAYPOINT, MAV_CMD_NAV_LAND} << false;
    QTest::newRow("landing between two flights") << MAV_TYPE_QUADROTOR << QList<int>{MAV_CMD_NAV_WAYPOINT, MAV_CMD_NAV_LAND, MAV_CMD_NAV_WAYPOINT, MAV_CMD_NAV_WAYPOINT} << false;
    QTest::newRow("loiter in place of a landing") << MAV_TYPE_QUADROTOR << QList<int>{MAV_CMD_NAV_WAYPOINT, MAV_CMD_NAV_LOITER_TIME} << true;
    QTest::newRow("return that ends on the ground") << MAV_TYPE_FIXED_WING << QList<int>{MAV_CMD_NAV_LOITER_TIME, MAV_CMD_NAV_RETURN_TO_LAUNCH} << false;
    QTest::newRow("return at the altitude of the mission") << MAV_TYPE_QUADROTOR << QList<int>{MAV_CMD_NAV_LOITER_TIME, MAV_CMD_NAV_RETURN_TO_LAUNCH} << true;
    QTest::newRow("take-off along the first leg") << MAV_TYPE_FIXED_WING << QList<int>{MAV_CMD_NAV_TAKEOFF, MAV_CMD_NAV_LOITER_TIME} << false;
    QTest::newRow("flight on from the take-off leg") << MAV_TYPE_FIXED_WING << QList<int>{MAV_CMD_NAV_TAKEOFF, MAV_CMD_NAV_LOITER_TIME, MAV_CMD_NAV_WAYPOINT} << true;
    QTest::newRow("take-off straight up") << MAV_TYPE_QUADROTOR << QList<int>{MAV_CMD_NAV_TAKEOFF, MAV_CMD_NAV_LOITER_TIME} << true;
}

// Waypoints are high up and in sight here. Landings and loiters are behind the hill, on the ground and 100 m above it.
void MissionSightTest::_testClimbLeavesOutTheGround()
{
    QFETCH(MAV_TYPE, vehicleType);
    QFETCH(QList<int>, commands);
    QFETCH(bool, climbHelps);

    QVERIFY_NO_FAILURE(_startPlan(MAV_AUTOPILOT_ARDUPILOTMEGA, vehicleType));
    for (const int command : std::as_const(commands)) {
        if (command == MAV_CMD_NAV_TAKEOFF) {
            QVERIFY(_missionController->insertTakeoffItem(fromHill(-kSightDistance, 0), -1));
            continue;
        }
        const bool high = command == MAV_CMD_NAV_WAYPOINT;
        SimpleMissionItem* const item = _addWaypoint(high ? fromHill(-kSightDistance, -1500) : fromHill(kSightDistance, 0), 0);
        QVERIFY(item);
        item->setCommand(command);
        item->altitude()->setRawValue(high ? 500 : ((command == MAV_CMD_NAV_LOITER_TIME) ? 100 : 0));
    }
    _sight->setEnabled(true);

    // Whatever the climb, what is hidden is told
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->hiddenFraction() > 0) && !_sight->hiddenPath().isEmpty(), TestTimeout::mediumMs());
    const double inSight = lowestAltitudeInSight(QPointF(-kSightDistance, 0), kSightGround + 2, QPointF(kSightDistance, 0));
    QVERIFY_NO_FAILURE(_waitForClimb(climbHelps ? (inSight - kSightGround - 100) : 0));
    QCOMPARE(qIsNaN(_sight->maxSightAltitude()), !climbHelps);
}

// The leg that leads to a landing pattern is of the type of a landing, but ends where the approach begins
void MissionSightTest::_testWayToALandingPatternCountsForTheClimb()
{
    QVERIFY_NO_FAILURE(_startPlan(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_FIXED_WING));
    // From high over the hill to an approach that begins behind it, and on to a touchdown that is hidden more
    QVERIFY(_addWaypoint(fromHill(kSightDistance, 2000), 1500));
    auto* const landing =
        qobject_cast<FixedWingLandingComplexItem*>(_missionController->insertComplexMissionItem(FixedWingLandingComplexItem::canonicalName, fromHill(kSightDistance, 0), -1));
    QVERIFY(landing);
    landing->useLoiterToAlt()->setRawValue(false);
    // Keep the approach point fixed when the altitude changes. A fixed glide slope would move it.
    landing->valueSetIsDistance()->setRawValue(true);
    landing->setLandingCoordinate(fromHill(kSightDistance, 0));
    const QGeoCoordinate approach = fromHill(kSightDistance, 400);
    landing->setFinalApproachCoordinate(approach);
    landing->finalApproachAltitude()->setRawValue(100);
    QCOMPARE_LT(landing->finalApproachCoordinate().distanceTo(approach), 1.);
    _sight->setEnabled(true);

    const double approachInSight = lowestAltitudeInSight(QPointF(-kSightDistance, 0), kSightGround + 2, QPointF(kSightDistance, 400));
    QVERIFY_NO_FAILURE(_waitForClimb(approachInSight - kSightGround - 100));
    QVERIFY2(std::abs(_sight->maxSightAltitude() - approachInSight) < 2, qPrintable(QString::number(_sight->maxSightAltitude())));
}

void MissionSightTest::_testSeriesFollowTheTerrainProfile_data()
{
    QTest::addColumn<QString>("plan");  ///< name of a pattern, or of a plan file with other items

    for (const char* const pattern : {SurveyComplexItem::canonicalName, CorridorScanComplexItem::canonicalName, StructureScanComplexItem::canonicalName,
                                      FixedWingLandingComplexItem::canonicalName, VTOLLandingComplexItem::canonicalName}) {
        QTest::newRow(pattern) << QString::fromLatin1(pattern);
    }
    // Every altitude frame, take-off, landing and return, loiter, a spline and items without a position
    const QDir plansDir(QStringLiteral(":/unittest/manualTestPlans"));
    const QStringList planFiles = plansDir.entryList({QStringLiteral("TerrainTest-*.plan")}, QDir::Files);
    QVERIFY(!planFiles.isEmpty());
    for (const QString& planFile : planFiles) {
        QTest::newRow(qPrintable(planFile)) << plansDir.filePath(planFile);
    }
}

// All of the mission has to be in the hidden line, at the distances and altitudes that the terrain profile gives it
void MissionSightTest::_testSeriesFollowTheTerrainProfile()
{
    QFETCH(QString, plan);

    const bool landsOnWings = plan == QString::fromLatin1(FixedWingLandingComplexItem::canonicalName);
    const bool landsVertically = plan == QString::fromLatin1(VTOLLandingComplexItem::canonicalName);
    QVERIFY_NO_FAILURE(_startPlan(
        landsVertically ? MAV_AUTOPILOT_PX4 : MAV_AUTOPILOT_ARDUPILOTMEGA, landsVertically ? MAV_TYPE_VTOL_FIXEDROTOR : (landsOnWings ? MAV_TYPE_FIXED_WING : MAV_TYPE_QUADROTOR)));
    if (plan.endsWith(QStringLiteral(".plan"))) {
        _masterController->loadFromFile(plan);
        if (plan.endsWith(QStringLiteral("ArduRover.plan")) || plan.endsWith(QStringLiteral("ArduSub.plan"))) {
            // The chart still has a path in the submarine plan, but neither vehicle has a flight to check.
            const TerrainProfile* const profile = _missionController->terrainProfile();
            QVERIFY(profile);
            QTRY_VERIFY_WITH_TIMEOUT((profile->totalDistance() > 0) && !profile->loading() && !profile->clearanceSupported(), TestTimeout::longMs());
            _sight->setEnabled(true);
            QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::NoMission), TestTimeout::mediumMs());
            QVERIFY(_sight->hiddenPath().isEmpty());
            QVERIFY(_sight->hiddenProfile().isEmpty());
            QVERIFY(qIsNaN(_sight->hiddenFraction()));
            return;
        }
    } else {
        QVERIFY(_addWaypoint(fromHill(2500, -1000), 80));
        const QGeoCoordinate corner = fromHill(2500, 0);
        const QList<QGeoCoordinate> square = squareAt(corner);
        VisualMissionItem* const pattern = _missionController->insertComplexMissionItem(plan, corner, -1);
        QVERIFY(pattern);
        if (auto* const survey = qobject_cast<SurveyComplexItem*>(pattern)) {
            survey->surveyAreaPolygon()->appendVertices(square);
        } else if (auto* const corridor = qobject_cast<CorridorScanComplexItem*>(pattern)) {
            corridor->corridorPolyline()->appendVertices(square.first(3));
        } else if (auto* const structure = qobject_cast<StructureScanComplexItem*>(pattern)) {
            structure->structurePolygon()->appendVertices(square);
        } else if (auto* const landing = qobject_cast<LandingComplexItem*>(pattern)) {
            landing->setLandingCoordinate(corner);
        }
        if (!landsOnWings && !landsVertically) {
            QVERIFY(_addWaypoint(fromHill(2500, 1000), 60));
        }
    }
    QVERIFY_NO_FAILURE(_compareWithTheTerrainProfile(true));
}

// A pattern that follows the terrain has no legs before its terrain is known, but a length that moves what comes after it
void MissionSightTest::_testItemWithoutLegsKeepsItsDistance()
{
    QVERIFY_NO_FAILURE(_startPlan());
    const auto addSurvey = [this](const QGeoCoordinate& corner) {
        auto* const survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, corner, -1));
        if (survey) {
            survey->surveyAreaPolygon()->appendVertices(squareAt(corner));
        }
        return survey;
    };
    QVERIFY(_addWaypoint(fromHill(2500, -1000), 80));
    SurveyComplexItem* const survey = addSurvey(fromHill(2500, 0));
    SurveyComplexItem* const surveyWithoutLegs = addSurvey(fromHill(2500, 800));
    SimpleMissionItem* const next = _addWaypoint(fromHill(2000, 1500), 60);
    QVERIFY(survey && surveyWithoutLegs && next);
    QVERIFY(_addWaypoint(fromHill(2000, -1000), 60));
    QTRY_VERIFY_WITH_TIMEOUT((survey->flightPathSegments()->count() > 2) && (surveyWithoutLegs->flightPathSegments()->count() > 2), TestTimeout::mediumMs());
    surveyWithoutLegs->flightPathSegments()->clearAndDeleteContents();
    emit _missionController->recalcTerrainProfile();

    QVERIFY_NO_FAILURE(_compareWithTheTerrainProfile(false));
    QCOMPARE(surveyWithoutLegs->flightPathSegments()->count(), 0);
    const double unknown = surveyWithoutLegs->complexDistance();
    QVERIFY(unknown > 500);

    // Nobody knows what the terrain hides along it, though it hides much on both sides
    const auto& floor = _sight->floorProfile();
    const auto& ground = _sight->groundProfile();
    QVERIFY(!floor.isEmpty());
    QCOMPARE(ground.count(), floor.count());
    const double afterwards = surveyWithoutLegs->simpleFlightPathSegment()->totalDistance() + next->simpleFlightPathSegment()->totalDistance();
    const double length = floor.last().x();
    // Even a narrow strip of shading at either edge would imply we had checked part of the gap.
    const double gapEnd = length - afterwards;
    for (const double inside : {gapEnd - unknown + 0.1, gapEnd - (unknown / 2), gapEnd - 0.1}) {
        const auto heights = altitudesAt(ground, inside, 0);
        QVERIFY(std::isfinite(heights.first));
        QCOMPARE(altitudesAt(floor, inside, 0), heights);
    }
    QVERIFY2(
        std::abs(_sight->uncheckedFraction() - (unknown / length)) < 0.01, qPrintable(QStringLiteral("%1, expected %2").arg(_sight->uncheckedFraction()).arg(unknown / length)));
}

void MissionSightTest::_testShortStretchStaysInTheChart_data()
{
    QTest::addColumn<QPointF>("home");                ///< meters east and north of the hill
    QTest::addColumn<QList<QVector3D>>("waypoints");  ///< meters east and north of the hill, and AMSL
    QTest::addColumn<QPointF>("deepest");             ///< where the flight path is hidden most
    QTest::addColumn<double>("altitude");             ///< of the flight path there

    // Level, and only just hidden behind the top of the hill
    const QPointF home(-kSightDistance, 0);
    const QPointF behindTheHill(kSightDistance, 0);
    const float justHidden = static_cast<float>(lowestAltitudeInSight(home, kSightGround + 2, behindTheHill)) - 3;
    const QList<QVector3D> level = {{kSightDistance, -5000, justHidden}, {kSightDistance, 5000, justHidden}, {-2500, 5000, justHidden}, {-2500, -5000, justHidden}};
    QTest::newRow("behind the hill") << home << level << behindTheHill << static_cast<double>(justHidden);

    // The ground falls from 1000 m to 10 m where the slope region meets that of the hill, 3653 m west of the hill. The path
    // dips below the lowest altitude in sight over the high ground, and is above it again over the low ground: there the
    // hill hides most above the ground, but not the path.
    const QList<QVector3D> dip = {
        {-3790, 5000, 2600}, {-3790, 0, 2000}, {-3720, 0, 1700}, {-3670, 0, 1700}, {-3600, 0, 1900}, {-3600, -5000, 2600}, {2000, -5000, 2600}, {2000, 5000, 2600}};
    QTest::newRow("on a ridge beside a ravine") << QPointF(kSightDistance, 0) << dip << QPointF(-3720, 0) << 1700.0;
}

// Each point of the chart stands for some hundred meters of these missions, which are hidden for less than that
void MissionSightTest::_testShortStretchStaysInTheChart()
{
    QFETCH(QPointF, home);
    QFETCH(QList<QVector3D>, waypoints);
    QFETCH(QPointF, deepest);
    QFETCH(double, altitude);

    QVERIFY_NO_FAILURE(_startPlan());
    for (const QVector3D& waypoint : std::as_const(waypoints)) {
        QVERIFY(_addWaypoint(fromHill(waypoint.x(), waypoint.y()), waypoint.z(), AltitudeFrame::AltitudeFrameAbsolute));
    }
    _missionController->setHomePosition(fromHill(home.x(), home.y()));
    _sight->setEnabled(true);
    QVERIFY_NO_FAILURE(_waitForClimb(lowestAltitudeInSight(home, kSightGround + 2, deepest) - altitude));
    QVERIFY2((_sight->hiddenFraction() > 0) && (_sight->hiddenFraction() < 0.01), qPrintable(QString::number(_sight->hiddenFraction())));

    const auto& floorPoints = _sight->floorProfile();
    const auto& groundPoints = _sight->groundProfile();
    QVERIFY(floorPoints.count() > 2);
    QVERIFY2(floorPoints.count() <= 100, qPrintable(QString::number(floorPoints.count())));
    QCOMPARE(groundPoints.count(), floorPoints.count());
    QCOMPARE(floorPoints.first().x(), 0.0);
    double length = 0;
    for (qsizetype i = 1; i < waypoints.count(); i++) {
        length += waypoints[i].toVector2D().distanceToPoint(waypoints[i - 1].toVector2D());
    }
    QVERIFY2(std::abs(floorPoints.last().x() - length) < 20, qPrintable(QStringLiteral("%1, expected %2").arg(floorPoints.last().x()).arg(length)));

    // The area reaches over the hidden line by as much as the pilot has to climb
    double climb = 0;
    for (qsizetype i = 0; i < floorPoints.count(); i++) {
        QCOMPARE(groundPoints[i].x(), floorPoints[i].x());
        QVERIFY(!qIsNaN(groundPoints[i].y()));
        QVERIFY(floorPoints[i].y() >= groundPoints[i].y());
        const auto [lowest, highest] = altitudesAt(_sight->hiddenProfile(), floorPoints[i].x(), 0);
        if (lowest <= highest) {
            climb = std::max(climb, floorPoints[i].y() - highest);
        }
    }
    QVERIFY2(std::abs(climb - _sight->climbNeeded()) < 0.1, qPrintable(QStringLiteral("the chart shows %1 m, needed are %2 m").arg(climb).arg(_sight->climbNeeded())));
}

void MissionSightTest::_testSightIsDrawnOnlyOnTheAltitudeProfile()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY(_sight->floorProfile().isEmpty());
    QVERIFY(_sight->groundProfile().isEmpty());
    QVERIFY(_sight->hiddenProfile().isEmpty());

    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    TerrainProfile* const profile = _missionController->terrainProfile();
    QVERIFY(profile);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && !profile->loading() && (_sight->climbNeeded() > 100), TestTimeout::longMs());
    QVERIFY(_sight->floorProfile().count() > 2);
    QCOMPARE(_sight->floorProfile().count(), _sight->groundProfile().count());
    QCOMPARE_LT(std::abs(_sight->floorProfile().last().x() - profile->totalDistance()), 1.);
    QCOMPARE_LT(std::abs(_sight->groundProfile().first().y() - kSightGround), 1.);

    TerrainProfileChart chart;
    chart.setWidth(600);
    chart.setHeight(160);
    chart.setTerrainProfile(profile);
    QVERIFY(chart.setProperty("viewEnd", profile->totalDistance()));
    QVERIFY(chart.setProperty("sightColor", QColor(Qt::magenta)));
    QVERIFY(chart.setProperty("pathColor", QColor(Qt::blue)));
    const auto render = [&chart] {
        QImage image(chart.size().toSize(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        chart.paint(&painter);
        painter.end();
        return image;
    };

    // Changing the sight overlay must leave the clearance colours and scale intact.
    const QImage clearance = render();
    const double minimum = chart.minimumValue();
    const double maximum = chart.maximumValue();
    chart.setMissionSight(_sight.get());
    QCOMPARE(render(), clearance);
    QCOMPARE(chart.minimumValue(), minimum);
    QCOMPARE(chart.maximumValue(), maximum);

    QVERIFY(chart.setProperty("showAltitudes", true));
    const QImage withSight = render();
    chart.setMissionSight(nullptr);
    const QImage withoutSight = render();
    QVERIFY(withSight != withoutSight);
    chart.setMissionSight(_sight.get());
    _sight->setEnabled(false);
    QCOMPARE(render(), withoutSight);
    QVERIFY(_sight->floorProfile().isEmpty());
    QVERIFY(_sight->groundProfile().isEmpty());
    QVERIFY(_sight->hiddenProfile().isEmpty());
}

void MissionSightTest::_testJumpIsNotChecked_data()
{
    QTest::addColumn<int>("target");     ///< sequence number
    QTest::addColumn<int>("repeats");
    QTest::addColumn<double>("length");  ///< of the way that the jump flies

    // The mission: a speed, 1000 m to the north, 500 m to the east, a speed, the jump, a waypoint, and the return to home
    QTest::newRow("back to the first waypoint") << 2 << 10 << std::hypot(1000.0, 500.0);
    QTest::newRow("back to an item before it") << 1 << 1 << std::hypot(1000.0, 500.0);
    QTest::newRow("without an end") << 3 << -1 << 500.0;
    QTest::newRow("on to the return") << 8 << 1 << 2 * kSightDistance;
    QTest::newRow("no repeats") << 2 << 0 << 0.0;
    QTest::newRow("to nowhere") << 100 << 10 << 0.0;
}

// The mission has no leg for the way back of a jump. It may be behind the hill, so it is not passed over in silence.
void MissionSightTest::_testJumpIsNotChecked()
{
    QFETCH(int, target);
    QFETCH(int, repeats);
    QFETCH(double, length);

    QVERIFY_NO_FAILURE(_startPlan());
    const auto addCommand = [this](MAV_CMD command) {
        SimpleMissionItem* const item = _addWaypoint(fromHill(kSightDistance, 0), 0);
        if (item) {
            item->setCommand(command);
        }
        return item;
    };
    constexpr double kHigh = 2000;
    QVERIFY(addCommand(MAV_CMD_DO_CHANGE_SPEED));
    QVERIFY(_addWaypoint(fromHill(kSightDistance - 500, -1000), kHigh));
    QVERIFY(_addWaypoint(fromHill(kSightDistance - 500, 0), kHigh));
    QVERIFY(_addWaypoint(fromHill(kSightDistance, 0), kHigh));
    QVERIFY(addCommand(MAV_CMD_DO_CHANGE_SPEED));
    SimpleMissionItem* const jump = addCommand(MAV_CMD_DO_JUMP);
    QVERIFY(jump);
    jump->missionItem().setParam1(target);
    jump->missionItem().setParam2(repeats);
    QVERIFY(_addWaypoint(fromHill(kSightDistance, 700), kHigh));
    QVERIFY(addCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH));
    QVERIFY(addCommand(MAV_CMD_DO_JUMP));  // never reached
    _sight->setEnabled(true);

    const double checked = 1000 + 500 + 700 + std::hypot(2 * kSightDistance, 700.0);
    const double expected = length / (checked + length);
    QTRY_VERIFY2_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready) && (std::abs(_sight->uncheckedFraction() - expected) < 0.001),
                              qPrintable(QStringLiteral("%1 not checked, expected %2").arg(_sight->uncheckedFraction()).arg(expected)), TestTimeout::mediumMs());
    QCOMPARE(_sight->hiddenFraction(), 0.0);
    // The terrain profile does not have the way of the jump either
    QVERIFY_NO_FAILURE(_compareWithTheTerrainProfile(length == 0));

    // An edit of nothing but the jump is noticed
    jump->missionItem().setParam2(0);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->uncheckedFraction() == 0), TestTimeout::mediumMs());
}

// The terrain tiles end at 85.05 degrees. What is beyond is not in sight, only unknown.
void MissionSightTest::_testBeyondTheTilesIsNotChecked()
{
    QVERIFY_NO_FAILURE(_startPlan());
    _missionController->setHomePosition(QGeoCoordinate(85, 10.1));
    const QGeoCoordinate from(85, 10);
    const QGeoCoordinate to(85.1, 10);
    const QGeoCoordinate last(85.1, 10.1);
    QVERIFY(_addWaypoint(from, 300, AltitudeFrame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(to, 300, AltitudeFrame::AltitudeFrameAbsolute));
    // Of this one the altitude is not known either, and so of the leg to it
    QVERIFY(_addWaypoint(last, 300, AltitudeFrame::AltitudeFrameCalcAboveTerrain));
    _sight->setEnabled(true);

    const double checked = from.distanceTo(to) * (TerrainSample::kMaxLatitude - from.latitude()) / (to.latitude() - from.latitude());
    const double beyond = 1 - (checked / (from.distanceTo(to) + to.distanceTo(last)));
    QTRY_VERIFY2_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready) && (std::abs(_sight->uncheckedFraction() - beyond) < 0.01),
                              qPrintable(QStringLiteral("%1 not checked, expected %2").arg(_sight->uncheckedFraction()).arg(beyond)), TestTimeout::mediumMs());
    QCOMPARE(_sight->hiddenFraction(), 0.0);
    // The area in the chart has no gaps, and nothing is hidden where nothing is known
    const auto& floor = _sight->floorProfile();
    const auto& ground = _sight->groundProfile();
    QVERIFY(!floor.isEmpty());
    QCOMPARE(ground.count(), floor.count());
    QCOMPARE(floor.last(), ground.last());

    // From below the ground nothing is in sight, but what is beyond still does not count as hidden
    _sight->setObserverHeight(-1000);
    QTRY_VERIFY2_WITH_TIMEOUT(
        !_sight->busy() && (std::abs(_sight->hiddenFraction() - (1 - beyond)) < 0.01), qPrintable(QString::number(_sight->hiddenFraction())), TestTimeout::mediumMs());
    QVERIFY2(std::abs(_sight->uncheckedFraction() - beyond) < 0.01, qPrintable(QString::number(_sight->uncheckedFraction())));
    QVERIFY(std::abs(_sight->hiddenPath().last().value<QGeoCoordinate>().distanceTo(from) - checked) < 30);

    // Nothing can be checked at all without a known altitude, nor from beyond
    auto* const waypoint = _missionController->visualItems()->value<SimpleMissionItem*>(2);
    waypoint->setAltitudeFrame(AltitudeFrame::AltitudeFrameCalcAboveTerrain);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::NoTerrain, TestTimeout::mediumMs());
    waypoint->setAltitudeFrame(AltitudeFrame::AltitudeFrameAbsolute);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::Ready, TestTimeout::mediumMs());
    _missionController->setHomePosition(to);
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::NoTerrain, TestTimeout::mediumMs());
    QVERIFY(qIsNaN(_sight->hiddenFraction()));
}

void MissionSightTest::_testTooLarge()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && !_sight->hiddenPath().isEmpty(), TestTimeout::mediumMs());

    _missionController->setHomePosition(fromHill(3000000, 0));
    QTRY_COMPARE_WITH_TIMEOUT(_sight->status(), MissionSight::Status::TooLarge, TestTimeout::mediumMs());
    QVERIFY(_sight->hiddenPath().isEmpty());
}

namespace {

enum class SightInterruption
{
    SwitchedOff,
    PlanReplaced,
    ControllerTakenAway,
    ControllerDeleted,
    SightDeleted,
};

}  // namespace

void MissionSightTest::_testInterruptedWork_data()
{
    QTest::addColumn<SightInterruption>("interruption");

    QTest::newRow("switched off") << SightInterruption::SwitchedOff;
    QTest::newRow("another plan") << SightInterruption::PlanReplaced;
    QTest::newRow("no mission controller any more") << SightInterruption::ControllerTakenAway;
    QTest::newRow("mission controller deleted") << SightInterruption::ControllerDeleted;
    QTest::newRow("deleted") << SightInterruption::SightDeleted;
}

// Work whose result nobody wants any more ends without one, and leaves nothing behind
void MissionSightTest::_testInterruptedWork()
{
    QFETCH(SightInterruption, interruption);

    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100, 400));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->climbNeeded() > 100), TestTimeout::mediumMs());

    TestFixtures::ThreadPoolBlocker blocker;
    QVERIFY(blocker.isBlocking());
    _sight->setObserverHeight(3);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->findChildren<BackgroundJob*>().isEmpty(), TestTimeout::mediumMs());
    const QPointer<BackgroundJob> job = _sight->findChildren<BackgroundJob*>().first();
    QVERIFY(_sight->busy());

    switch (interruption) {
    case SightInterruption::SwitchedOff:
        _sight->setEnabled(false);
        break;
    case SightInterruption::PlanReplaced:
        _masterController->removeAll();
        break;
    case SightInterruption::ControllerTakenAway:
        _sight->setMissionController(nullptr);
        break;
    case SightInterruption::ControllerDeleted:
        _missionController = nullptr;
        _masterController.reset();
        break;
    case SightInterruption::SightDeleted:
        // Work that has not begun never does, so nothing is waited for
        _sight.reset();
        QVERIFY(job.isNull());
        return;
    }

    QCOMPARE(_sight->status(), MissionSight::Status::Off);
    QVERIFY(_sight->hiddenPath().isEmpty());

    // Nothing of the old mission comes in later either
    bool readyAgain = false;
    connect(_sight.get(), &MissionSight::resultChanged, this, [this, &readyAgain]() { readyAgain |= _sight->status() == MissionSight::Status::Ready; });
    blocker.release();
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && _sight->findChildren<BackgroundJob*>().isEmpty(), TestTimeout::mediumMs());
    QVERIFY(!readyAgain);
}

void MissionSightTest::_testSwitchedOffWhileTerrainLoads()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100, 400));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->climbNeeded() > 100), TestTimeout::mediumMs());

    // Asked for, but not answered: only MissionSight gets its events
    _sight->setObserverHeight(3);
    QCoreApplication::sendPostedEvents(_sight.get());
    QVERIFY(_sight->busy());
    QVERIFY(_sight->findChildren<BackgroundJob*>().isEmpty());
    _sight->setEnabled(false);

    // Requests are answered in their order
    bool laterOneAnswered = false;
    const TerrainRequest laterOne = TerrainElevation::instance()->requestHeights({fromHill(0, 0)}, this, [&laterOneAnswered](const TerrainHeights&) { laterOneAnswered = true; });
    QTRY_VERIFY_WITH_TIMEOUT(laterOneAnswered, TestTimeout::mediumMs());
    QVERIFY(_sight->findChildren<BackgroundJob*>().isEmpty());
    QCOMPARE(_sight->status(), MissionSight::Status::Off);

    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->climbNeeded() > 100), TestTimeout::mediumMs());
}

void MissionSightTest::_testLatestInputIsNext()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->climbNeeded() > 100), TestTimeout::mediumMs());

    // As the height is changed, faster than the work is done
    TestFixtures::ThreadPoolBlocker blocker;
    QVERIFY(blocker.isBlocking());
    int results = 0;
    connect(_sight.get(), &MissionSight::resultChanged, this, [this, &results]() { results += (_sight->status() == MissionSight::Status::Ready) ? 1 : 0; });
    const QList<double> heights = {10, 20, 30, 40, 50};
    for (const double height : heights) {
        _sight->setObserverHeight(height);
        QTRY_COMPARE_WITH_TIMEOUT(_sight->findChildren<BackgroundJob*>().count(), 1, TestTimeout::mediumMs());
        QCoreApplication::processEvents();
        QCOMPARE(_sight->findChildren<BackgroundJob*>().count(), 1);
    }
    QCOMPARE(results, 0);

    blocker.release();
    const double inSight = lowestAltitudeInSight(QPointF(-kSightDistance, 0), kSightGround + heights.last(), QPointF(kSightDistance, 0));
    QVERIFY_NO_FAILURE(_waitForClimb(inSight - kSightGround - 100));
    // The first, which was under way, and the last
    QCOMPARE(results, 2);
}

// The marks and numbers of a mission as it was before stay for a moment, so that nothing flickers, but no longer
void MissionSightTest::_testOldResultIsDropped()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    MissionSight upToDate;
    upToDate.setMissionController(_missionController);
    upToDate.setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->climbNeeded() > 100) && !upToDate.busy() && (upToDate.climbNeeded() > 100), TestTimeout::mediumMs());

    // As the height is changed, on and on, while the work is not done
    const auto changeHeight = [this]() { _sight->setObserverHeight(_sight->observerHeight() + 1); };
    const auto isGoneAfterAChange = [this, &changeHeight]() {
        changeHeight();
        return _sight->status() == MissionSight::Status::Off;
    };
    auto blocker = std::make_unique<TestFixtures::ThreadPoolBlocker>();
    QVERIFY(blocker->isBlocking());
    QElapsedTimer sinceChange;
    sinceChange.start();
    QTRY_VERIFY_WITH_TIMEOUT(isGoneAfterAChange(), TestTimeout::mediumMs());
    QCOMPARE_GT(sinceChange.elapsed(), 900);
    QVERIFY(_sight->hiddenPath().isEmpty());
    QVERIFY(_sight->busy());
    QCOMPARE(upToDate.status(), MissionSight::Status::Ready);

    // The result of the first change is an old one too when it comes. It stays as long.
    QElapsedTimer sinceResult;
    QObject context;
    connect(_sight.get(), &MissionSight::resultChanged, &context, [this, &blocker, &sinceResult]() {
        if (_sight->status() == MissionSight::Status::Ready) {
            sinceResult.start();
            blocker = std::make_unique<TestFixtures::ThreadPoolBlocker>();
        }
    });
    sinceChange.start();
    changeHeight();
    QTRY_VERIFY_WITH_TIMEOUT(sinceChange.hasExpired(300), TestTimeout::mediumMs());
    blocker->release();
    QTRY_VERIFY_WITH_TIMEOUT(sinceResult.isValid() && (_sight->status() == MissionSight::Status::Off), TestTimeout::mediumMs());
    QCOMPARE_GT(sinceResult.elapsed(), 900);
}

// As when a connection comes back
void MissionSightTest::_testMissingTerrainIsTakenUp()
{
    QVERIFY_NO_FAILURE(_startPlan());
    QVERIFY_NO_FAILURE(_addLegBehindTheHill(100));
    _sight->setEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::mediumMs());

    emit TerrainElevation::instance() -> missingTileLoaded();
    QVERIFY(_sight->busy());
    QTRY_VERIFY_WITH_TIMEOUT(!_sight->busy() && (_sight->status() == MissionSight::Status::Ready), TestTimeout::mediumMs());
}

UT_REGISTER_TEST(MissionSightTest)
