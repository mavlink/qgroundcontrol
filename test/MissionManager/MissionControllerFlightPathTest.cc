#include "MissionControllerFlightPathTest.h"

#include <QtCore/QCoreApplication>
#include <QtMath>
#include <QtTest/QSignalSpy>

#include "FlightPathSegment.h"
#include "MissionController.h"
#include "MissionSettingsItem.h"
#include "QGCMath.h"
#include "QmlObjectListModel.h"
#include "SimpleMissionItem.h"
#include "SurveyComplexItem.h"
#include "TerrainElevation.h"
#include "TerrainProfile.h"
#include "TerrainTest.h"
#include "TestFixtures.h"
#include "UnitTestCoords.h"

using namespace TestFixtures;

void MissionControllerFlightPathTest::_testFlightPathSegmentCacheReuse()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) takeoff(1) spacer(2) wp3(3) wp4(4) landWp(5)
    VisualMissionItem* takeoffItem = _missionController->insertTakeoffItem(home, 1);
    VisualMissionItem* spacerItem = _missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(50, 0), 2);
    SimpleMissionItem* wp3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 3));
    SimpleMissionItem* wp4 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 4));
    SimpleMissionItem* landWp = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(300, 0), 5));
    QVERIFY(takeoffItem);
    QVERIFY(spacerItem);
    QVERIFY(wp3);
    QVERIFY(wp4);
    QVERIFY(landWp);

    QmlObjectListModel* segments = _missionController->simpleFlightPathSegments();
    QCOMPARE_TRUE_WAIT(segments->count(), 5, TestTimeout::mediumMs());
    QVERIFY(settingsItem->simpleFlightPathSegment());
    QVERIFY(spacerItem->simpleFlightPathSegment());
    QCOMPARE(settingsItem->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTakeoff);
    QCOMPARE(spacerItem->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeGeneric);

    // Change frames/command underneath the cached segments. Segment type is CONSTANT, so these
    // changes schedule a recalc that must recreate the affected segments rather than reuse the
    // stale-typed ones, without needing any structural edit.
    FlightPathSegment* staleWp3Wp4 = wp3->simpleFlightPathSegment();
    FlightPathSegment* staleWp4Land = wp4->simpleFlightPathSegment();
    QVERIFY(staleWp3Wp4);
    QVERIFY(staleWp4Land);
    QCOMPARE(staleWp3Wp4->segmentType(), FlightPathSegment::SegmentTypeGeneric);
    QCOMPARE(staleWp4Land->segmentType(), FlightPathSegment::SegmentTypeGeneric);
    // Identity is compared as quintptr: on regression the stale segments are dangling and
    // QCOMPARE on QObject* dereferences them when formatting the failure message.
    const quintptr preRecalcHomeTakeoffPtr = quintptr(settingsItem->simpleFlightPathSegment());
    const quintptr staleWp3Wp4Ptr = quintptr(staleWp3Wp4);
    const quintptr staleWp4LandPtr = quintptr(staleWp4Land);

    wp3->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameTerrain);
    wp4->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameTerrain);
    landWp->setCommand(MAV_CMD_NAV_LAND);

    QTRY_VERIFY_WITH_TIMEOUT(quintptr(wp3->simpleFlightPathSegment()) != staleWp3Wp4Ptr, TestTimeout::mediumMs());
    QVERIFY(wp3->simpleFlightPathSegment());
    QVERIFY(wp4->simpleFlightPathSegment());
    QCOMPARE(wp3->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTerrainFrame);
    // Land item as pair.second overrides the terrain frame of wp4
    QVERIFY(quintptr(wp4->simpleFlightPathSegment()) != staleWp4LandPtr);
    QCOMPARE(wp4->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeLand);
    // Terrain frame comes from the pair's destination item: wp3 is Terrain, so the spacer->wp3 leg is TerrainFrame
    QVERIFY(spacerItem->simpleFlightPathSegment());
    QCOMPARE(spacerItem->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTerrainFrame);
    // Untouched pairs are reused as-is
    QCOMPARE(quintptr(settingsItem->simpleFlightPathSegment()), preRecalcHomeTakeoffPtr);
    QCOMPARE(settingsItem->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTakeoff);

    const quintptr postFrameChangeWp3Ptr = quintptr(wp3->simpleFlightPathSegment());
    const quintptr postFrameChangeWp4Ptr = quintptr(wp4->simpleFlightPathSegment());

    // Removing the spacer triggers a structural recalc: pairs whose computed type changed must be
    // recreated with the new type, pairs whose type is unchanged must be reused.
    _missionController->removeVisualItem(2);
    QCOMPARE_TRUE_WAIT(segments->count(), 4, TestTimeout::mediumMs());

    QVERIFY(settingsItem->simpleFlightPathSegment());
    QVERIFY(takeoffItem->simpleFlightPathSegment());
    QVERIFY(wp3->simpleFlightPathSegment());
    QVERIFY(wp4->simpleFlightPathSegment());
    QCOMPARE(quintptr(settingsItem->simpleFlightPathSegment()), preRecalcHomeTakeoffPtr);
    QCOMPARE(settingsItem->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTakeoff);
    // The new takeoff->wp3 leg arrives at a terrain-frame item
    QCOMPARE(takeoffItem->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTerrainFrame);
    QCOMPARE(quintptr(wp3->simpleFlightPathSegment()), postFrameChangeWp3Ptr);
    QCOMPARE(wp3->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTerrainFrame);
    QCOMPARE(quintptr(wp4->simpleFlightPathSegment()), postFrameChangeWp4Ptr);
    QCOMPARE(wp4->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeLand);

    const quintptr segHomeTakeoffPtr = quintptr(settingsItem->simpleFlightPathSegment());
    const quintptr segWp3Wp4Ptr = quintptr(wp3->simpleFlightPathSegment());
    const quintptr segWp4LandPtr = quintptr(wp4->simpleFlightPathSegment());

    // Recalc again without touching these pairs: every segment must be reused as-is,
    // including takeoff/land segments whose type never equals SegmentTypeTerrainFrame.
    _missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(75, 0), 2);
    QCOMPARE_TRUE_WAIT(segments->count(), 5, TestTimeout::mediumMs());

    QVERIFY(wp3->simpleFlightPathSegment());
    QVERIFY(wp4->simpleFlightPathSegment());
    QCOMPARE(quintptr(settingsItem->simpleFlightPathSegment()), segHomeTakeoffPtr);
    QCOMPARE(quintptr(wp3->simpleFlightPathSegment()), segWp3Wp4Ptr);
    QCOMPARE(quintptr(wp4->simpleFlightPathSegment()), segWp4LandPtr);
    QCOMPARE(wp3->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeTerrainFrame);
    QCOMPARE(wp4->simpleFlightPathSegment()->segmentType(), FlightPathSegment::SegmentTypeLand);
}

void MissionControllerFlightPathTest::_itemBelowTerrainIsFlaggedAsCollision_data()
{
    QTest::addColumn<double>("secondHeightAboveTerrain");

    QTest::newRow("oneItemAboveTerrain") << 50.0;
    // Every altitude in the mission is the same: there is no range of altitudes to place the items in
    QTest::newRow("allItemsAtTheSameAltitude") << -5.0;
}

void MissionControllerFlightPathTest::_itemBelowTerrainIsFlaggedAsCollision()
{
    QFETCH(double, secondHeightAboveTerrain);

    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const QGeoCoordinate center = TerrainTest::flat10Region().center();
    _missionController->setHomePosition(center);
    const double terrain = UnitTestTerrainData::Flat10Region::amslElevation;
    const QList<double> heightsAboveTerrain = {-5.0, secondHeightAboveTerrain};
    QList<SimpleMissionItem*> waypoints;
    for (int i = 0; i < heightsAboveTerrain.count(); i++) {
        auto* const waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(center.atDistanceAndAzimuth(100.0 * (i + 1), 0.0), i + 1));
        QVERIFY(waypoint);
        waypoint->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
        waypoint->altitude()->setRawValue(terrain + heightsAboveTerrain[i]);
        waypoints.append(waypoint);
    }

    for (int i = 0; i < waypoints.count(); i++) {
        QTRY_COMPARE_WITH_TIMEOUT(waypoints[i]->terrainAltitude(), terrain, TestTimeout::longMs());
        QTRY_COMPARE_WITH_TIMEOUT(waypoints[i]->terrainCollision(), heightsAboveTerrain[i] < 0.0, TestTimeout::longMs());
    }
}

void MissionControllerFlightPathTest::_movedLegIgnoresItsEarlierTerrain()
{
    const QGeoCoordinate hill = TerrainTest::hillRegion().center();
    const QGeoCoordinate from = hill.atDistanceAndAzimuth(1000, 270);
    const QGeoCoordinate beyondHill = hill.atDistanceAndAzimuth(1000, 90);
    const QGeoCoordinate beforeHill = hill.atDistanceAndAzimuth(700, 270);
    // With the tiles loaded the first request is answered before the one for the moved leg is sent
    QTRY_VERIFY_WITH_TIMEOUT(TerrainElevation::instance()->heightsIfLoaded({from, hill, beyondHill}).has_value(), TestTimeout::longMs());

    FlightPathSegment segment(FlightPathSegment::SegmentTypeGeneric, from, 100, beyondHill, 100, true /* queryTerrainData */, nullptr);
    const QSignalSpy collisionSpy(&segment, &FlightPathSegment::terrainCollisionChanged);
    segment.setCoordinate2(beforeHill);
    QVERIFY(segment.terrainQueryPending());
    QTRY_VERIFY_WITH_TIMEOUT(!segment.terrainQueryPending() && !segment.amslTerrainHeights().isEmpty(), TestTimeout::longMs());
    QCOMPARE(collisionSpy.count(), 0);
    QCOMPARE_LT(segment.amslTerrainHeights().count() * segment.distanceBetween(), 400.);

    segment.setCoordinate2(beyondHill);
    QTRY_VERIFY_WITH_TIMEOUT(segment.terrainCollision(), TestTimeout::longMs());
}

void MissionControllerFlightPathTest::_testSegmentMidpointIsHalfwayAlongTheLeg_data()
{
    QTest::addColumn<bool>("spline");
    QTest::addColumn<bool>("vertical");
    QTest::addColumn<double>("originAlt");
    QTest::addColumn<double>("destinationAlt");

    QTest::newRow("straight leg") << false << false << 100.0 << 200.0;
    QTest::newRow("straight leg with an unknown altitude") << false << false << 100.0 << qQNaN();
    QTest::newRow("spline leg") << true << false << 100.0 << 200.0;
    // A climb straight up has no length to be halfway along: its midpoint is halfway up
    QTest::newRow("vertical leg") << false << true << 100.0 << 200.0;
}

void MissionControllerFlightPathTest::_testSegmentMidpointIsHalfwayAlongTheLeg()
{
    QFETCH(bool, spline);
    QFETCH(bool, vertical);
    QFETCH(double, originAlt);
    QFETCH(double, destinationAlt);

    const QGeoCoordinate start = Coord::zurich();
    const QGeoCoordinate launch = start.atDistanceAndAzimuth(300, 0);
    const QGeoCoordinate origin(launch.latitude(), launch.longitude(), originAlt);
    const QGeoCoordinate target = vertical ? launch : launch.atDistanceAndAzimuth(300, 90);
    const QGeoCoordinate destination(target.latitude(), target.longitude(), destinationAlt);
    FlightPathSegment segment(FlightPathSegment::SegmentTypeGeneric, origin, originAlt, destination, destinationAlt, false /* queryTerrainData */, nullptr);

    // The legs of the path the vehicle flies: the two ends, or the samples of a spline arriving from the south
    QList<QGeoCoordinate> path = {origin, destination};
    if (spline) {
        const QList<FlightPathSegment::SplinePoint> points = {
            {.coord = QGeoCoordinate(start.latitude(), start.longitude(), originAlt), .navTarget = true},
            {.coord = origin, .flyThrough = true, .navTarget = true},
            {.coord = destination, .spline = true, .navTarget = true},
        };
        const QVariantList splinePath = FlightPathSegment::splineSegmentPath(points, 2);
        QVERIFY(splinePath.count() > 2);
        // The map moves its split button when the path changes, so the midpoint must already be that of the new path
        QGeoCoordinate midpointOnChange;
        connect(&segment, &FlightPathSegment::splinePathChanged, &segment, [&] { midpointOnChange = segment.midpoint(); });
        segment.setSplinePath(splinePath);
        QCOMPARE(midpointOnChange, segment.midpoint());
        path.clear();
        for (const QVariant& sample : splinePath) {
            path.append(sample.value<QGeoCoordinate>());
        }
    }

    double pathLength = 0;
    for (int i = 1; i < path.count(); i++) {
        pathLength += path[i - 1].distanceTo(path[i]);
    }
    QVERIFY(qAbs(pathLength - segment.totalDistance()) < 0.01);

    // A point is on the path, with the length asked for behind it, at the altitude the path has there
    const auto verifyOnPath = [&path](const QGeoCoordinate& point, double expectedLengthBefore) {
        QVERIFY(point.isValid());
        double lengthBefore = qQNaN();
        double altitudeOnPath = qQNaN();
        double travelled = 0;
        for (int i = 1; i < path.count(); i++) {
            const double legLength = path[i - 1].distanceTo(path[i]);
            const double toPoint = path[i - 1].distanceTo(point);
            if (qIsNaN(lengthBefore) && (qAbs(toPoint + point.distanceTo(path[i]) - legLength) < 0.01)) {
                lengthBefore = travelled + toPoint;
                const double along = (legLength > 0) ? (toPoint / legLength) : 0.5;
                altitudeOnPath = path[i - 1].altitude() + ((path[i].altitude() - path[i - 1].altitude()) * along);
            }
            travelled += legLength;
        }
        QVERIFY2(!qIsNaN(lengthBefore), "The point is not on the path");
        QVERIFY2(qAbs(lengthBefore - expectedLengthBefore) < 0.1, qPrintable(QString::number(lengthBefore)));
        QVERIFY2((qIsNaN(altitudeOnPath) && qIsNaN(point.altitude())) || (qAbs(point.altitude() - altitudeOnPath) < 0.01), qPrintable(QString::number(point.altitude())));
    };

    const QGeoCoordinate midpoint = segment.midpoint();
    QVERIFY_NO_FAILURE(verifyOnPath(midpoint, pathLength / 2));
    if (!qIsNaN(destinationAlt)) {
        QVERIFY((midpoint.altitude() > originAlt) && (midpoint.altitude() < destinationAlt));
    }

    if (vertical) {
        // No distance leads up a leg that has none
        QCOMPARE(segment.pointAtDistance(0), origin);
        return;
    }
    for (const double fraction : {0.0, 0.3, 0.5, 0.8, 1.0}) {
        QVERIFY_NO_FAILURE(verifyOnPath(segment.pointAtDistance(segment.totalDistance() * fraction), pathLength * fraction));
    }

    if (spline) {
        // The curve leaves the chord between the two ends, so their midpoint is not on it
        QVERIFY(midpoint.distanceTo(origin.atDistanceAndAzimuth(150, 90)) > 5.0);
    }
}

void MissionControllerFlightPathTest::_testSurveyFollowsTheHomeAltitude()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    const auto moveHome = [this](QGeoCoordinate place, double altitude) {
        place.setAltitude(altitude);
        _missionController->setHomePosition(place);
    };
    const QGeoCoordinate hilltop = TerrainTest::hillRegion().center();
    const QGeoCoordinate valley = hilltop.atDistanceAndAzimuth(1000, 270);
    const double hilltopHeight = UnitTestTerrainData::heightAt(hilltop);
    const double valleyHeight = UnitTestTerrainData::heightAt(valley);

    // Planned from the hilltop, a survey over the hill is clear of it
    moveHome(hilltop, hilltopHeight);
    auto* const survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, hilltop, -1));
    QVERIFY(survey);
    survey->surveyAreaPolygon()->appendVertices(QList<QGeoCoordinate>{
        hilltop.atDistanceAndAzimuth(100, 315), hilltop.atDistanceAndAzimuth(100, 45), hilltop.atDistanceAndAzimuth(100, 135), hilltop.atDistanceAndAzimuth(100, 225)});
    const double heightAboveHome = survey->cameraCalc()->distanceToSurface()->rawValue().toDouble();
    const QmlObjectListModel* const segments = survey->flightPathSegments();
    // Within 1 m: the height at the center of a terrain tile's pixel is not exactly that of the hilltop
    const auto segmentsFollow = [segments, heightAboveHome](double homeAltitude) {
        const double altitude = homeAltitude + heightAboveHome;
        for (int i = 0; i < segments->count(); i++) {
            const FlightPathSegment* const segment = segments->value<FlightPathSegment*>(i);
            // False for an altitude that is not known (NaN), too
            const bool atAltitude = QGC::fuzzyCompare(segment->coord1AMSLAlt(), altitude, 1.0) && QGC::fuzzyCompare(segment->coord2AMSLAlt(), altitude, 1.0);
            if (segment->amslTerrainHeights().isEmpty() || !atAltitude) {
                return false;
            }
        }
        return segments->count() > 0;
    };
    QTRY_VERIFY_WITH_TIMEOUT(segmentsFollow(hilltopHeight), TestTimeout::longMs());
    QVERIFY(!survey->terrainCollision());

    // Dragging home preserves its altitude. Dragging the multicopter takeoff item can leave it unknown.
    QSignalSpy rebuildSpy(segments, &QAbstractItemModel::modelReset);
    moveHome(hilltop.atDistanceAndAzimuth(500, 270), hilltopHeight);
    QVERIFY(segmentsFollow(hilltopHeight));
    moveHome(valley, qQNaN());
    QVERIFY(segmentsFollow(hilltopHeight));

    // Planned from the valley, the same survey runs into the hill
    moveHome(valley, valleyHeight);
    QVERIFY(segmentsFollow(valleyHeight));
    QVERIFY(survey->terrainCollision());
    const TerrainProfile* const profile = _missionController->terrainProfile();
    QVERIFY(profile);
    QTRY_VERIFY_WITH_TIMEOUT(!profile->patternHitPath().isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(rebuildSpy.count(), 0);

    // Rebuild twice before the terrain replies. Only the second set of segments can contribute to the warning.
    for (int i = 0; i < 2; ++i) {
        survey->setCoordinate(survey->coordinate().atDistanceAndAzimuth(10, 0));
        QCoreApplication::sendPostedEvents(survey, QEvent::MetaCall);
    }
    QCOMPARE(rebuildSpy.count(), 2);
    QCoreApplication::sendPostedEvents(TerrainElevation::instance(), QEvent::MetaCall);
    QTRY_VERIFY_WITH_TIMEOUT(segmentsFollow(valleyHeight) && survey->terrainCollision(), TestTimeout::longMs());
    moveHome(hilltop, hilltopHeight);
    QVERIFY(segmentsFollow(hilltopHeight));
    QVERIFY(!survey->terrainCollision());
    QTRY_VERIFY_WITH_TIMEOUT(profile->patternHitPath().isEmpty(), TestTimeout::mediumMs());
}

void MissionControllerFlightPathTest::_testSegmentPointFollowsTheTerrain()
{
    // Over the top of a hill at a constant 50 m above it
    constexpr double kClearance = 50;
    constexpr double kEndAlt = UnitTestTerrainData::Flat10Region::amslElevation + kClearance;
    const QGeoCoordinate hilltop = TerrainTest::hillRegion().center();
    const FlightPathSegment segment(FlightPathSegment::SegmentTypeTerrainFrame, hilltop.atDistanceAndAzimuth(1000, 270), kEndAlt, hilltop.atDistanceAndAzimuth(1000, 90), kEndAlt,
                                    true /* queryTerrainData */, nullptr);
    QVERIFY(qIsNaN(segment.pointAtDistance(1000).altitude()));

    QTRY_VERIFY_WITH_TIMEOUT(!segment.amslTerrainHeights().isEmpty(), TestTimeout::mediumMs());
    for (const double distance : {0.0, 300.0, 850.0, 1000.0, 1234.0, 1900.0, segment.totalDistance()}) {
        const QGeoCoordinate point = segment.pointAtDistance(distance);
        const double expectedAlt = UnitTestTerrainData::heightAt(point) + kClearance;
        QVERIFY2(qAbs(point.altitude() - expectedAlt) < 1.0, qPrintable(QStringLiteral("%1 m at %2 m, expected %3 m").arg(point.altitude()).arg(distance).arg(expectedAlt)));
    }
}

void MissionControllerFlightPathTest::_testLegFromHomeStartsAtTakeoffAltitude_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("climb");

    QTest::newRow("multirotor") << int(MAV_TYPE_QUADROTOR) << true;
    QTest::newRow("fixed wing") << int(MAV_TYPE_FIXED_WING) << false;
}

void MissionControllerFlightPathTest::_testLegFromHomeStartsAtTakeoffAltitude()
{
    QFETCH(int, vehicleType);
    QFETCH(bool, climb);

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, static_cast<MAV_TYPE>(vehicleType));

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) takeoff(1) wp2(2): an ArduPilot takeoff has no coordinate, so the straight leg leaving home starts after
    // the vertical climb rather than on the ground; a fixed wing climbs out along the leg instead
    SimpleMissionItem* takeoffItem = qobject_cast<SimpleMissionItem*>(_missionController->insertTakeoffItem(home, 1));
    SimpleMissionItem* wp2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2));
    QVERIFY(takeoffItem);
    QVERIFY(wp2);
    QVERIFY(!takeoffItem->specifiesCoordinate());
    takeoffItem->altitude()->setRawValue(30.0);
    wp2->altitude()->setRawValue(80.0);

    QTRY_VERIFY_WITH_TIMEOUT(settingsItem->simpleFlightPathSegment(), TestTimeout::mediumMs());
    FlightPathSegment* segment = settingsItem->simpleFlightPathSegment();
    QVERIFY(segment->splinePath().isEmpty());
    const auto expectedStartAlt = [&] { return climb ? takeoffItem->amslExitAlt() : settingsItem->amslExitAlt(); };
    QCOMPARE(segment->coord1AMSLAlt(), expectedStartAlt());
    QCOMPARE(segment->coord2AMSLAlt(), wp2->amslEntryAlt());

    takeoffItem->altitude()->setRawValue(50.0);
    QTRY_COMPARE_WITH_TIMEOUT(segment->coord1AMSLAlt(), expectedStartAlt(), TestTimeout::mediumMs());
}

void MissionControllerFlightPathTest::_testReturnLegStaysLevel_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("level");

    QTest::newRow("multirotor") << int(MAV_TYPE_QUADROTOR) << true;
    QTest::newRow("fixed wing") << int(MAV_TYPE_FIXED_WING) << false;
}

void MissionControllerFlightPathTest::_testReturnLegStaysLevel()
{
    QFETCH(int, vehicleType);
    QFETCH(bool, level);

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, static_cast<MAV_TYPE>(vehicleType));

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) takeoff(1) wp2(2) rtl(3): a multirotor flies the return leg at wp2's altitude and descends over home
    QVERIFY(_missionController->insertTakeoffItem(home, 1));
    SimpleMissionItem* wp2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2));
    SimpleMissionItem* rtl = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home, 3));
    QVERIFY(wp2);
    QVERIFY(rtl);
    rtl->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);
    wp2->altitude()->setRawValue(40.0);

    QTRY_VERIFY_WITH_TIMEOUT(wp2->simpleFlightPathSegment(), TestTimeout::mediumMs());
    FlightPathSegment* returnLeg = wp2->simpleFlightPathSegment();
    QVERIFY(returnLeg->coordinate2().distanceTo(home) < 0.1);
    const auto expectedEndAlt = [&] { return level ? wp2->amslExitAlt() : settingsItem->amslEntryAlt(); };
    QCOMPARE(returnLeg->coord1AMSLAlt(), wp2->amslExitAlt());
    QCOMPARE(returnLeg->coord2AMSLAlt(), expectedEndAlt());

    wp2->altitude()->setRawValue(60.0);
    QTRY_COMPARE_WITH_TIMEOUT(returnLeg->coord2AMSLAlt(), expectedEndAlt(), TestTimeout::mediumMs());
}

void MissionControllerFlightPathTest::_testReturnLegIsMeasuredStraight()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) takeoff(1) splineA(2) wpB(3) wpC(4) rtl(5), with wpC on top of splineA: the return leg from wpC
    // to home must be measured as its own chord, not mistaken for the curved home -> splineA leg that ends at
    // the same coordinate
    QVERIFY(_missionController->insertTakeoffItem(home, 1));
    const QGeoCoordinate cornerA = home.atDistanceAndAzimuth(200, 0);
    SimpleMissionItem* splineA = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(cornerA, 2));
    SimpleMissionItem* wpB = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(200, 90), 3));
    SimpleMissionItem* wpC = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(cornerA, 4));
    SimpleMissionItem* rtl = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(cornerA, 5));
    QVERIFY(splineA);
    QVERIFY(wpB);
    QVERIFY(wpC);
    QVERIFY(rtl);
    splineA->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    rtl->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);

    QTRY_VERIFY_WITH_TIMEOUT(settingsItem->simpleFlightPathSegment() && !settingsItem->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    QmlObjectListModel* segments = _missionController->simpleFlightPathSegments();
    double expectedTotalDistance = 0;
    for (int i = 0; i < segments->count(); i++) {
        expectedTotalDistance += segments->value<FlightPathSegment*>(i)->totalDistance();
    }
    QVERIFY(wpC->simpleFlightPathSegment());
    const double returnLegLength = wpC->simpleFlightPathSegment()->totalDistance();
    QCOMPARE(returnLegLength, cornerA.distanceTo(home));
    // The mission total covers the legs between items; the return leg only counts towards the flown distance
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), expectedTotalDistance - returnLegLength, TestTimeout::mediumMs());
    QCOMPARE_TRUE_WAIT(_missionController->missionHoverDistance() + _missionController->missionCruiseDistance(), expectedTotalDistance, TestTimeout::mediumMs());
}

void MissionControllerFlightPathTest::_testSplitSegmentTracksSegmentRebuild_data()
{
    QTest::addColumn<QGroundControlQmlGlobal::AltitudeFrame>("initialFrame");
    QTest::addColumn<bool>("editPreviousItem");
    QTest::addColumn<QGroundControlQmlGlobal::AltitudeFrame>("newFrame");
    QTest::addColumn<int>("newCommand");
    QTest::addColumn<bool>("segmentRecreated");
    QTest::addColumn<FlightPathSegment::SegmentType>("recreatedSegmentType");

    const auto relative = QGroundControlQmlGlobal::AltitudeFrameRelative;
    const auto terrain = QGroundControlQmlGlobal::AltitudeFrameTerrain;
    const int keepCommand = MAV_CMD_NAV_WAYPOINT;

    // Segment type changes: the segment is deleted and a new one created for the same item pair
    QTest::newRow("current item to terrain frame") << relative << false << terrain << keepCommand << true << FlightPathSegment::SegmentTypeTerrainFrame;
    QTest::newRow("current item from terrain frame") << terrain << false << relative << keepCommand << true << FlightPathSegment::SegmentTypeGeneric;
    QTest::newRow("current item to land command") << relative << false << relative << int(MAV_CMD_NAV_LAND) << true << FlightPathSegment::SegmentTypeLand;

    // Item pair is no longer linked: the segment is deleted with no replacement
    QTest::newRow("current item to non-coordinate command") << relative << false << relative << int(MAV_CMD_DO_CHANGE_SPEED) << false << FlightPathSegment::SegmentTypeGeneric;
    QTest::newRow("current item to return to launch") << relative << false << relative << int(MAV_CMD_NAV_RETURN_TO_LAUNCH) << false << FlightPathSegment::SegmentTypeGeneric;
    QTest::newRow("previous item to land command") << relative << true << relative << int(MAV_CMD_NAV_LAND) << false << FlightPathSegment::SegmentTypeGeneric;
    QTest::newRow("previous item to non-coordinate command") << relative << true << relative << int(MAV_CMD_DO_CHANGE_SPEED) << false << FlightPathSegment::SegmentTypeGeneric;
}

void MissionControllerFlightPathTest::_testSplitSegmentTracksSegmentRebuild()
{
    QFETCH(QGroundControlQmlGlobal::AltitudeFrame, initialFrame);
    QFETCH(bool, editPreviousItem);
    QFETCH(QGroundControlQmlGlobal::AltitudeFrame, newFrame);
    QFETCH(int, newCommand);
    QFETCH(bool, segmentRecreated);
    QFETCH(FlightPathSegment::SegmentType, recreatedSegmentType);

    // Terrain frame is only selectable in the Plan view on ArduPilot
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);
    _missionController->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameMixed);

    // home(0) wp1(1) wp2(2), wp2 is the current item so wp1->wp2 is the split segment
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1, true /* makeCurrentItem */));
    SimpleMissionItem* wp2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2, true /* makeCurrentItem */));
    QVERIFY(wp1);
    QVERIFY(wp2);
    wp2->setAltitudeFrame(initialFrame);

    const auto splitSegment = [this]() { return _missionController->property("splitSegment").value<FlightPathSegment*>(); };
    QVERIFY_TRUE_WAIT(splitSegment() != nullptr, TestTimeout::mediumMs());
    QCOMPARE(splitSegment(), wp1->simpleFlightPathSegment());

    QSignalSpy staleSplitSegmentDestroyedSpy(splitSegment(), &QObject::destroyed);
    QSignalSpy splitSegmentChangedSpy(_missionController, &MissionController::splitSegmentChanged);

    // None of these edits reselect the current item, so only the segment recalc can update splitSegment
    SimpleMissionItem* editedItem = editPreviousItem ? wp1 : wp2;
    editedItem->setAltitudeFrame(newFrame);
    editedItem->setCommand(newCommand);
    QCOMPARE_TRUE_WAIT(staleSplitSegmentDestroyedSpy.count(), 1, TestTimeout::mediumMs());

    // Identity is compared as quintptr: on regression splitSegment is dangling and
    // QCOMPARE on QObject* dereferences it when formatting the failure message.
    if (segmentRecreated) {
        QVERIFY(wp1->simpleFlightPathSegment());
        QCOMPARE(quintptr(splitSegment()), quintptr(wp1->simpleFlightPathSegment()));
        QCOMPARE(wp1->simpleFlightPathSegment()->segmentType(), recreatedSegmentType);
    } else {
        QCOMPARE(quintptr(splitSegment()), quintptr(0));
    }
    QCOMPARE(splitSegmentChangedSpy.count(), 1);
}

void MissionControllerFlightPathTest::_testSplitSegmentWhenCurrentItemGainsCoordinate()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1, true /* makeCurrentItem */));
    SimpleMissionItem* wp2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2, true /* makeCurrentItem */));
    QVERIFY(wp1);
    QVERIFY(wp2);

    const auto splitSegment = [this]() { return _missionController->property("splitSegment").value<FlightPathSegment*>(); };
    QVERIFY_TRUE_WAIT(splitSegment() != nullptr, TestTimeout::mediumMs());

    // Current item loses its coordinate: no split segment
    wp2->setCommand(MAV_CMD_DO_CHANGE_SPEED);
    QVERIFY_TRUE_WAIT(splitSegment() == nullptr, TestTimeout::mediumMs());

    // Current item regains a coordinate without being reselected: wp1->wp2 must become the split segment
    QSignalSpy splitSegmentChangedSpy(_missionController, &MissionController::splitSegmentChanged);
    wp2->setMapCenterHintForCommandChange(home.atDistanceAndAzimuth(200, 0));
    wp2->setCommand(MAV_CMD_NAV_WAYPOINT);
    QVERIFY_TRUE_WAIT(wp1->simpleFlightPathSegment() != nullptr, TestTimeout::mediumMs());

    QCOMPARE(quintptr(splitSegment()), quintptr(wp1->simpleFlightPathSegment()));
    QCOMPARE(splitSegmentChangedSpy.count(), 1);
}

void MissionControllerFlightPathTest::_testSplitSegmentNotOnLegFromHome()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    QVERIFY(_missionController->insertTakeoffItem(home, 1, true /* makeCurrentItem */));

    // A takeoff links home to the first item, but that leg must never offer the split UI
    QVERIFY_TRUE_WAIT(settingsItem->simpleFlightPathSegment() != nullptr, TestTimeout::mediumMs());
    QCOMPARE(quintptr(_missionController->property("splitSegment").value<FlightPathSegment*>()), quintptr(0));
}

UT_REGISTER_TEST(MissionControllerFlightPathTest)
