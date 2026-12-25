#include "MissionControllerTest.h"

#include <QtCore/QRegularExpression>
#include <QtGraphs/QLineSeries>
#include <QtMath>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "CameraCalc.h"
#include "CorridorScanComplexItem.h"
#include "GeoFenceController.h"
#include "LandingComplexItem.h"
#include "MissionController.h"
#include "MissionSettingsItem.h"
#include "MultiSignalSpy.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "QmlObjectListModel.h"
#include "RallyPointController.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "StructureScanComplexItem.h"
#include "SurveyComplexItem.h"
#include "TakeoffMissionItem.h"
#include "TerrainProfile.h"
#include "TestFixtures.h"
#include "UnitTestCoords.h"
#include "UnitsSettings.h"
#include "Vehicle.h"

using namespace TestFixtures;

namespace {

// Coordinate checks involve geodesic reconstruction
constexpr double kCoordToleranceMeters = 0.5;
// Altitude checks are direct arithmetic
constexpr double kAltToleranceMeters = 1e-4;

}  // namespace

void MissionControllerTest::_testEmptyVehicle_data()
{
    TestData::addAutopilotRows();
}

void MissionControllerTest::_testEmptyVehicle()
{
    UT_FETCH_AUTOPILOT();
    Q_UNUSED(autopilotName);
    // ArduPilot metadata includes an invalid enum value; skip warning is expected for that autopilot.
    ignoreLogMessage("FirmwarePlugin.ParameterMetaData", QtWarningMsg, QRegularExpression("Skipping invalid enum value"));
    _initForFirmwareType(autopilot);
    // FYI: A significant amount of empty vehicle testing is in _initForFirmwareType since that
    // sets up an empty vehicle
    QmlObjectListModel* visualItems = _missionController->visualItems();
    QVERIFY(visualItems);
    VisualMissionItem* visualItem = visualItems->value<VisualMissionItem*>(0);
    QVERIFY(visualItem);
    _setupVisualItemSignals(visualItem);
}

void MissionControllerTest::_setupVisualItemSignals(VisualMissionItem* visualItem)
{
    MultiSignalSpy visualItemSpy;
    QVERIFY(visualItemSpy.init(visualItem));
}

void MissionControllerTest::_testLandToolInsertsSingleRtl_data()
{
    QTest::addColumn<int>("vehicleClass");

    QTest::newRow("RoverBoat") << static_cast<int>(QGCMAVLink::VehicleClassRoverBoat);
    QTest::newRow("MultiRotor") << static_cast<int>(QGCMAVLink::VehicleClassMultiRotor);
}

void MissionControllerTest::_testLandToolInsertsSingleRtl()
{
    // Multiple landing patterns are a fixed-wing/VTOL concept. For other vehicle types the
    // Land tool inserts RTL and must not offer a second insert once the plan has one.
    // Offline planning (no connected vehicle) matches the report in issue #14957.
    QFETCH(int, vehicleClass);

    AppSettings* appSettings = SettingsManager::instance()->appSettings();
    appSettings->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(MAV_AUTOPILOT_ARDUPILOTMEGA));
    appSettings->offlineEditingVehicleClass()->setRawValue(vehicleClass);
    Fact* const allowMultipleLandingPatterns = SettingsManager::instance()->planViewSettings()->allowMultipleLandingPatterns();
    allowMultipleLandingPatterns->setRawValue(true);

    _masterController = std::make_unique<PlanMasterController>();
    _masterController->setFlyView(false);
    _missionController = _masterController->missionController();
    MultiSignalSpy missionControllerSpy;
    QVERIFY(missionControllerSpy.init(_missionController));
    _masterController->start();
    QVERIFY(missionControllerSpy.waitForSignal("visualItemsReset", TestTimeout::mediumMs()));

    _missionController->setHomePosition(Coord::zurich());

    // Vehicles which support a takeoff command only allow takeoff insert on an empty plan
    if (!_missionController->property("isInsertLandValid").toBool()) {
        QVERIFY(_missionController->insertTakeoffItem(Coord::zurich(), 1, true /* makeCurrentItem */));
    }
    QCOMPARE(_missionController->property("isInsertLandValid").toBool(), true);

    VisualMissionItem* landItem = _missionController->insertLandItem(Coord::zurich(), -1, true /* makeCurrentItem */);
    SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(landItem);
    QVERIFY(simpleItem);
    QCOMPARE(simpleItem->mavCommand(), MAV_CMD_NAV_RETURN_TO_LAUNCH);

    QCOMPARE(_missionController->property("hasLandItem").toBool(), true);
    QCOMPARE(_missionController->property("isInsertLandValid").toBool(), false);
}

void MissionControllerTest::_testGimbalRecalc()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    // Use coordinate fixtures for test waypoints
    const QList<QGeoCoordinate> waypoints = Coord::waypointPath(Coord::zurich(), 4);
    for (int i = 0; i < waypoints.count(); ++i) {
        _missionController->insertSimpleMissionItem(waypoints[i], i + 1);
    }
    // No specific gimbal yaw set yet
    for (int i = 1; i < _missionController->visualItems()->count(); i++) {
        VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
        QVERIFY(qIsNaN(visualItem->missionGimbalYaw()));
    }
    // Specify gimbal yaw on settings item should generate yaw on all subsequent items
    const int yawIndex = 2;
    SimpleMissionItem* item = _missionController->visualItems()->value<SimpleMissionItem*>(yawIndex);
    item->cameraSection()->setSpecifyGimbal(true);
    item->cameraSection()->gimbalYaw()->setRawValue(0.0);
    SettingsManager::instance()->planViewSettings()->showGimbalOnlyWhenSet()->setRawValue(false);
    QVERIFY_TRUE_WAIT(([&]() {
                          for (int i = 1; i < _missionController->visualItems()->count(); i++) {
                              VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
                              if (i >= yawIndex) {
                                  if (!qFuzzyCompare(visualItem->missionGimbalYaw() + 1.0, 1.0)) {
                                      return false;
                                  }
                              } else if (!qIsNaN(visualItem->missionGimbalYaw())) {
                                  return false;
                              }
                          }
                          return true;
                      }()),
                      TestTimeout::mediumMs());
    for (int i = 1; i < _missionController->visualItems()->count(); i++) {
        VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
        if (i >= yawIndex) {
            QCOMPARE(visualItem->missionGimbalYaw(), 0.0);
        } else {
            QVERIFY(qIsNaN(visualItem->missionGimbalYaw()));
        }
    }
}

void MissionControllerTest::_testVehicleYawRecalc()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    double wpDistance = 1000;
    double wpAngleInc = 45;
    double wpAngle = 0;
    int cMissionItems = 4;
    QGeoCoordinate currentCoord(0, 0);
    _missionController->insertSimpleMissionItem(currentCoord, 1);
    for (int i = 2; i <= cMissionItems; i++) {
        wpAngle += wpAngleInc;
        currentCoord = currentCoord.atDistanceAndAzimuth(wpDistance, wpAngle);
        _missionController->insertSimpleMissionItem(currentCoord, i);
    }
    QVERIFY_TRUE_WAIT(([&]() {
                          double expectedVehicleYaw = wpAngleInc;
                          for (int i = 2; i < cMissionItems; i++) {
                              VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
                              if (!qFuzzyCompare(visualItem->missionVehicleYaw() + 1.0, expectedVehicleYaw + 1.0)) {
                                  return false;
                              }
                              if (i <= cMissionItems - 1) {
                                  expectedVehicleYaw += wpAngleInc;
                              }
                          }
                          return true;
                      }()),
                      TestTimeout::mediumMs());
    // No specific vehicle yaw set yet. Vehicle yaw should track flight path.
    double expectedVehicleYaw = wpAngleInc;
    for (int i = 2; i < cMissionItems; i++) {
        VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
        QCOMPARE(visualItem->missionVehicleYaw(), expectedVehicleYaw);
        if (i <= cMissionItems - 1) {
            expectedVehicleYaw += wpAngleInc;
        }
    }
    SimpleMissionItem* simpleItem = _missionController->visualItems()->value<SimpleMissionItem*>(3);
    simpleItem->missionItem().setParam4(66);
    QVERIFY_TRUE_WAIT(([&]() {
                          double expectedYaw = wpAngleInc;
                          for (int i = 2; i < cMissionItems; i++) {
                              VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
                              const double expected = (i == 3) ? 66.0 : expectedYaw;
                              if (!qFuzzyCompare(visualItem->missionVehicleYaw() + 1.0, expected + 1.0)) {
                                  return false;
                              }
                              if (i <= cMissionItems - 1) {
                                  expectedYaw += wpAngleInc;
                              }
                          }
                          return true;
                      }()),
                      TestTimeout::mediumMs());
    // All item should track vehicle path except for the one changed
    expectedVehicleYaw = wpAngleInc;
    for (int i = 2; i < cMissionItems; i++) {
        VisualMissionItem* visualItem = _missionController->visualItems()->value<VisualMissionItem*>(i);
        QCOMPARE(visualItem->missionVehicleYaw(), i == 3 ? 66.0 : expectedVehicleYaw);
        if (i <= cMissionItems - 1) {
            expectedVehicleYaw += wpAngleInc;
        }
    }
}

void MissionControllerTest::_testMissionTimeKnownWhenReturningFromTerrainFrameSurvey()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);

    const QGeoCoordinate coordinate = Coord::zurich();
    _missionController->setHomePosition(coordinate);
    auto* const survey = qobject_cast<TransectStyleComplexItem*>(_missionController->insertComplexMissionItem(QStringLiteral("Survey"), coordinate, 1));
    QVERIFY(survey);
    survey->surveyAreaPolygon()->appendVertices(QList<QGeoCoordinate>{
        coordinate.atDistanceAndAzimuth(100, 315), coordinate.atDistanceAndAzimuth(100, 45), coordinate.atDistanceAndAzimuth(100, 135), coordinate.atDistanceAndAzimuth(100, 225)});
    // The vehicle follows the terrain: the survey has no altitude to descend home from
    survey->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameTerrain);
    QVERIFY(qIsNaN(survey->amslExitAlt()));
    auto* const rtl = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(coordinate, 2));
    QVERIFY(rtl);
    rtl->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);

    QVERIFY_TRUE_WAIT(_missionController->missionTotalDistance() > 0.0, TestTimeout::mediumMs());
    QVERIFY2(!qIsNaN(_missionController->missionTime()), "The mission time is unknown");
    QCOMPARE_GT(_missionController->missionTime(), 0.0);
}

void MissionControllerTest::_testLoiterTurnsDistance()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate coordinate = Coord::zurich();
    _missionController->setHomePosition(coordinate);
    SimpleMissionItem* loiterItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(coordinate, 1));
    QVERIFY(loiterItem);

    loiterItem->setCommand(MAV_CMD_NAV_LOITER_TURNS);
    const double initialDistance = 2.0 * M_PI * qAbs(loiterItem->missionItem().param3()) * qAbs(loiterItem->missionItem().param1());
    QVERIFY(initialDistance > 0.0);
    QCOMPARE(loiterItem->loiterDistance(), initialDistance);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), initialDistance, TestTimeout::mediumMs());

    loiterItem->missionItem().setParam3(40.0);
    loiterItem->missionItem().setParam1(2.5);
    const double turnsDistance = 2.0 * M_PI * 40.0 * 2.5;
    QCOMPARE(loiterItem->loiterDistance(), turnsDistance);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), turnsDistance, TestTimeout::mediumMs());

    loiterItem->missionItem().setParam3(-25.0);

    const double expectedDistance = 2.0 * M_PI * 25.0 * 2.5;
    QCOMPARE(loiterItem->loiterDistance(), expectedDistance);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), expectedDistance, TestTimeout::mediumMs());
    QCOMPARE(_missionController->missionPlannedDistance(), expectedDistance);
    QCOMPARE(_missionController->missionCruiseDistance(), expectedDistance);
    QCOMPARE(_missionController->missionTime(), expectedDistance / _masterController->controllerVehicle()->defaultCruiseSpeed());

    loiterItem->missionItem().setParam3(0.0);
    QCOMPARE(loiterItem->loiterDistance(), 0.0);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), 0.0, TestTimeout::mediumMs());

    loiterItem->missionItem().setParam3(25.0);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), expectedDistance, TestTimeout::mediumMs());

    QSignalSpy loiterDistanceSpy(loiterItem, &SimpleMissionItem::loiterDistanceChanged);
    loiterItem->setCommand(MAV_CMD_NAV_WAYPOINT);
    QVERIFY(loiterDistanceSpy.count() > 0);
    QCOMPARE(loiterItem->loiterDistance(), 0.0);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), 0.0, TestTimeout::mediumMs());
}

void MissionControllerTest::_testDoJumpDistance()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    // Two waypoints 100 m apart along the same azimuth, then a jump back to the first. The
    // home -> wp1 leg is not counted (no takeoff item), so each repetition adds the wp1 -> wp2
    // and wp2 -> wp1 legs: R repeats total (2R + 1) legs.
    const QGeoCoordinate wp1 = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate wp2 = home.atDistanceAndAzimuth(200.0, 0.0);
    _missionController->insertSimpleMissionItem(wp1, 1);
    _missionController->insertSimpleMissionItem(wp2, 2);
    SimpleMissionItem* jumpItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(wp2, 3));
    QVERIFY(jumpItem);
    jumpItem->setCommand(MAV_CMD_DO_JUMP);
    jumpItem->missionItem().setParam1(1.0);  // Target wp1 (sequence 1)
    jumpItem->missionItem().setParam2(0.0);  // No repeats: fly straight through

    const double legDistance = wp1.distanceTo(wp2);
    QVERIFY(legDistance > 0.0);

    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), legDistance, TestTimeout::mediumMs());

    jumpItem->missionItem().setParam2(2.0);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), 5.0 * legDistance, TestTimeout::mediumMs());

    // Editing the repeat count recalculates the totals live
    jumpItem->missionItem().setParam2(3.0);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), 7.0 * legDistance, TestTimeout::mediumMs());
}

void MissionControllerTest::_testDoJumpInfiniteLoop()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    const QGeoCoordinate wp1 = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate wp2 = home.atDistanceAndAzimuth(200.0, 0.0);
    _missionController->insertSimpleMissionItem(wp1, 1);
    _missionController->insertSimpleMissionItem(wp2, 2);
    SimpleMissionItem* jumpItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(wp2, 3));
    QVERIFY(jumpItem);
    jumpItem->setCommand(MAV_CMD_DO_JUMP);
    jumpItem->missionItem().setParam1(1.0);
    jumpItem->missionItem().setParam2(-1.0);  // ArduPilot: repeat indefinitely

    // An endless loop is walked only once (no hang, no step-limit warning), so the totals are the
    // single round: home -> wp1 is not counted (no takeoff item), leaving the one wp1 -> wp2 leg
    const double legDistance = wp1.distanceTo(wp2);
    QVERIFY(legDistance > 0.0);
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), legDistance, TestTimeout::mediumMs());

    // The per-iteration cost is reported for the "(+loop*n)" repeat display: the wp1 -> wp2 loop
    // body flown forward plus the wp2 -> wp1 jump leg back to the target
    QCOMPARE_TRUE_WAIT(_missionController->endlessLoopDistance(), 2.0 * legDistance, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(_missionController->endlessLoopTime() > 0.0, TestTimeout::mediumMs());

    // The target's hold time is incurred on every iteration, not just the first pass.
    SimpleMissionItem* targetItem = qobject_cast<SimpleMissionItem*>(_missionController->visualItems()->value<VisualMissionItem*>(1));
    QVERIFY(targetItem);
    const double loopTimeWithoutHold = _missionController->endlessLoopTime();
    targetItem->missionItem().setParam1(10.0);
    QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopTime() - (loopTimeWithoutHold + 10.0)) < 0.001, TestTimeout::mediumMs());

    // The exit cost of a loiter at the end of the loop body is part of the iteration.
    SimpleMissionItem* loiterItem = qobject_cast<SimpleMissionItem*>(_missionController->visualItems()->value<VisualMissionItem*>(2));
    QVERIFY(loiterItem);
    loiterItem->setCommand(MAV_CMD_NAV_LOITER_TURNS);
    loiterItem->missionItem().setParam1(2.0);
    loiterItem->missionItem().setParam3(25.0);
    const double loiterDistance = loiterItem->loiterDistance();
    QVERIFY(loiterDistance > 0.0);
    const double expectedLoopDistance = 2.0 * legDistance + loiterDistance;
    QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());

    // Removing the endless repeat clears the per-iteration cost
    jumpItem->missionItem().setParam2(0.0);
    QCOMPARE_TRUE_WAIT(_missionController->endlessLoopDistance(), 0.0, TestTimeout::mediumMs());
    QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
}

void MissionControllerTest::_testDoJumpMixedLoops()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    const QGeoCoordinate a = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate b = home.atDistanceAndAzimuth(200.0, 0.0);
    const QGeoCoordinate c = home.atDistanceAndAzimuth(300.0, 0.0);
    _missionController->insertSimpleMissionItem(a, 1);
    _missionController->insertSimpleMissionItem(b, 2);
    SimpleMissionItem* finiteJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 3));
    QVERIFY(finiteJump);
    finiteJump->setCommand(MAV_CMD_DO_JUMP);
    finiteJump->missionItem().setParam1(1.0);
    finiteJump->missionItem().setParam2(1.0);
    _missionController->insertSimpleMissionItem(c, 4);
    SimpleMissionItem* endlessJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(c, 5));
    QVERIFY(endlessJump);
    endlessJump->setCommand(MAV_CMD_DO_JUMP);
    endlessJump->missionItem().setParam1(1.0);
    endlessJump->missionItem().setParam2(-1.0);

    // Once the finite jump is exhausted, the endless iteration flies a -> b -> c -> a.
    const double expectedLoopDistance = a.distanceTo(b) + b.distanceTo(c) + c.distanceTo(a);
    QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
}

void MissionControllerTest::_testDoJumpZeroTarget()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    const QGeoCoordinate a = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate b = home.atDistanceAndAzimuth(200.0, 0.0);
    _missionController->insertSimpleMissionItem(a, 1);
    _missionController->insertSimpleMissionItem(b, 2);
    SimpleMissionItem* jumpItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 3));
    QVERIFY(jumpItem);
    jumpItem->setCommand(MAV_CMD_DO_JUMP);
    jumpItem->missionItem().setParam1(0.0);
    jumpItem->missionItem().setParam2(1.0);

    // Item 0 is the home waypoint. The repeated pass includes the legs home -> a and b -> home.
    const double expectedDistance = 2.0 * a.distanceTo(b) + b.distanceTo(home) + home.distanceTo(a);
    QVERIFY_TRUE_WAIT(qAbs(_missionController->missionTotalDistance() - expectedDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());

    VisualMissionItem* firstWaypoint = _missionController->visualItems()->value<VisualMissionItem*>(1);
    QVERIFY(firstWaypoint);
    QVERIFY_TRUE_WAIT(firstWaypoint->simpleFlightPathSegment() != nullptr, TestTimeout::mediumMs());
    TerrainProfile profile;
    profile.setMissionController(_missionController);
    QLineSeries terrainSeries;
    QLineSeries flightSeries;
    QLineSeries missingSeries;
    QLineSeries collisionSeries;
    profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);
    QVERIFY(flightSeries.count() > 0);
    QCOMPARE_FUZZY(flightSeries.at(flightSeries.count() - 1).x(), expectedDistance, kCoordToleranceMeters);

    jumpItem->missionItem().setParam2(-1.0);
    const double expectedLoopDistance = home.distanceTo(a) + a.distanceTo(b) + b.distanceTo(home);
    QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
}

void MissionControllerTest::_testDoJumpNonCoordinateLoop()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    const QGeoCoordinate a = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate b = home.atDistanceAndAzimuth(200.0, 0.0);
    _missionController->insertSimpleMissionItem(a, 1);
    SimpleMissionItem* targetDelay = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 2));
    QVERIFY(targetDelay);
    targetDelay->setCommand(MAV_CMD_CONDITION_DELAY);
    targetDelay->missionItem().setParam1(10.0);
    _missionController->insertSimpleMissionItem(b, 3);
    SimpleMissionItem* trailingDelay = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
    QVERIFY(trailingDelay);
    trailingDelay->setCommand(MAV_CMD_CONDITION_DELAY);
    trailingDelay->missionItem().setParam1(5.0);
    SimpleMissionItem* jumpItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 5));
    QVERIFY(jumpItem);
    jumpItem->setCommand(MAV_CMD_DO_JUMP);
    jumpItem->missionItem().setParam1(2.0);
    jumpItem->missionItem().setParam2(-1.0);

    // Only the delays remain in this cyclic iteration: the sole coordinate is b, so its return leg
    // has zero length and the incoming a -> b leg is not charged again.
    QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopTime() - 15.0) < 0.001, TestTimeout::mediumMs());
    QCOMPARE_TRUE_WAIT(_missionController->endlessLoopDistance(), 0.0, TestTimeout::mediumMs());
}

void MissionControllerTest::_testDoJumpProfileSeries()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    // Same mission as _testDoJumpDistance: two waypoints 100 m apart, then a jump back to the
    // first. Only the wp1 -> wp2 leg has a cached segment: a fixed wing mission without a
    // takeoff item has no home -> wp1 leg, and a DO_JUMP item does not specify a coordinate.
    const QGeoCoordinate wp1 = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate wp2 = home.atDistanceAndAzimuth(200.0, 0.0);
    _missionController->insertSimpleMissionItem(wp1, 1);
    _missionController->insertSimpleMissionItem(wp2, 2);
    SimpleMissionItem* jumpItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(wp2, 3));
    QVERIFY(jumpItem);
    jumpItem->setCommand(MAV_CMD_DO_JUMP);
    jumpItem->missionItem().setParam1(1.0);
    jumpItem->missionItem().setParam2(0.0);

    // The segment cache is populated asynchronously
    QVERIFY_TRUE_WAIT(_missionController->visualItems()->value<VisualMissionItem*>(1)->simpleFlightPathSegment() != nullptr, TestTimeout::mediumMs());

    // The profile graph draws every walked leg, so a jump loop repeats the loop body along the
    // distance axis instead of leaving the repeated distance empty
    TerrainProfile profile;
    profile.setMissionController(_missionController);
    QLineSeries terrainSeries;
    QLineSeries flightSeries;
    QLineSeries missingSeries;
    QLineSeries collisionSeries;

    profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);
    const double straightThrough = flightSeries.at(flightSeries.count() - 1).x();
    QVERIFY(straightThrough > 0.0);

    jumpItem->missionItem().setParam2(2.0);
    profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);
    // R = 2 flies (2R + 1) = 5 legs of the straight-through leg distance
    QCOMPARE(flightSeries.at(flightSeries.count() - 1).x(), 5.0 * straightThrough);

    // Markers: one pin per pass of every flown item. The walk visits the home item once and
    // wp1/wp2 three times each, so the looped waypoints get a pin at every repeat.
    VisualMissionItem* item1 = _missionController->visualItems()->value<VisualMissionItem*>(1);
    VisualMissionItem* item2 = _missionController->visualItems()->value<VisualMissionItem*>(2);
    QVERIFY(item1 && item2);
    QCOMPARE(profile.chartPins().count(), 7);  // Home plus one pin per pass of wp1 and wp2

    QList<double> wp1Distances;
    QList<double> wp2Distances;
    for (const QVariant& pin : profile.chartPins()) {
        const QVariantMap pinMap = pin.toMap();
        VisualMissionItem* pinItem = qvariant_cast<VisualMissionItem*>(pinMap.value(QStringLiteral("item")));
        if (pinItem == item1) {
            wp1Distances.append(pinMap.value(QStringLiteral("distance")).toDouble());
        } else if (pinItem == item2) {
            wp2Distances.append(pinMap.value(QStringLiteral("distance")).toDouble());
        }
    }

    // wp1 sits at the origin (no home leg) and repeats every two legs, wp2 one leg further on
    QCOMPARE(wp1Distances.count(), 3);
    QCOMPARE(wp2Distances.count(), 3);
    QCOMPARE_FUZZY(wp1Distances.at(0), 0.0, kCoordToleranceMeters);
    QCOMPARE_FUZZY(wp1Distances.at(1), 2.0 * straightThrough, kCoordToleranceMeters);
    QCOMPARE_FUZZY(wp1Distances.at(2), 4.0 * straightThrough, kCoordToleranceMeters);
    QCOMPARE_FUZZY(wp2Distances.at(0), straightThrough, kCoordToleranceMeters);
    QCOMPARE_FUZZY(wp2Distances.at(1), 3.0 * straightThrough, kCoordToleranceMeters);
    QCOMPARE_FUZZY(wp2Distances.at(2), 5.0 * straightThrough, kCoordToleranceMeters);

    // Terrain: the synthesized jump-leg segment samples terrain like a flown leg. Tile fetches
    // are environment dependent, so wait for the flown leg's terrain first; with the tile
    // cached, the jump-leg queries complete synchronously on the next updateSeries.
    FlightPathSegment* cachedSegment = item1->simpleFlightPathSegment();
    QVERIFY(cachedSegment);
    QSignalSpy terrainSpy(cachedSegment, &FlightPathSegment::amslTerrainHeightsChanged);
    const bool terrainAvailable = !cachedSegment->amslTerrainHeights().isEmpty() || terrainSpy.wait(TestTimeout::mediumMs());
    profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);

    if (terrainAvailable) {
        // The terrain line runs through every repeat, including the wp2 -> wp1 jumps, and the
        // jump legs are no longer flagged as missing terrain
        QCOMPARE(missingSeries.count(), 0);
        int jumpLegTerrainPoints = 0;
        for (int i = 0; i < terrainSeries.count(); i++) {
            const double x = terrainSeries.at(i).x();
            if ((x > straightThrough && x < 2.0 * straightThrough) || (x > 3.0 * straightThrough && x < 4.0 * straightThrough)) {
                jumpLegTerrainPoints++;
            }
        }
        QVERIFY(jumpLegTerrainPoints >= 2);
    } else {
        // No terrain access: the jump legs fall back to the missing-terrain band like flown legs
        QVERIFY(missingSeries.count() > 0);
    }

    // An endless (repeat = -1) loop is graphed as a single round: the walk does not repeat, so
    // there are no repeated legs and each item gets one pin instead of one per pass
    jumpItem->missionItem().setParam2(-1.0);
    profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);
    QCOMPARE(flightSeries.at(flightSeries.count() - 1).x(), straightThrough);
    QCOMPARE(profile.chartPins().count(), 3);  // Home plus wp1 and wp2, each visited once
}

void MissionControllerTest::_testDoJumpEndlessLoopEdgeCases_data()
{
    QTest::addColumn<int>("scenario");
    QTest::newRow("forward target") << 0;
    QTest::newRow("land inside loop") << 1;
    QTest::newRow("post land target") << 2;
    QTest::newRow("RTL") << 3;
    QTest::newRow("multiple endless jumps") << 4;
    QTest::newRow("RTL skipped waypoint") << 5;
    QTest::newRow("finite repeat termination") << 6;
    QTest::newRow("post land home target") << 7;
    QTest::newRow("forward backward cycle") << 8;
    QTest::newRow("finite forward then endless") << 9;
    QTest::newRow("stabilized cycle") << 10;
    QTest::newRow("multiple endless stabilized cycles") << 11;
    QTest::newRow("land as final loop coordinate") << 12;
}

void MissionControllerTest::_testDoJumpEndlessLoopEdgeCases()
{
    QFETCH(int, scenario);
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    const QGeoCoordinate a = home.atDistanceAndAzimuth(100.0, 0.0);
    const QGeoCoordinate b = home.atDistanceAndAzimuth(200.0, 90.0);
    const QGeoCoordinate c = home.atDistanceAndAzimuth(300.0, 45.0);

    if (scenario == 0) {
        // H, A, Jf(C, -1), B, C, Jb(A, -1): B is skipped by Jf, and both
        // endless jumps contribute one cyclic iteration.
        _missionController->insertSimpleMissionItem(a, 1);
        SimpleMissionItem* forwardJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 2));
        _missionController->insertSimpleMissionItem(b, 3);
        _missionController->insertSimpleMissionItem(c, 4);
        SimpleMissionItem* backwardJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(c, 5));
        QVERIFY(forwardJump && backwardJump);
        forwardJump->setCommand(MAV_CMD_DO_JUMP);
        forwardJump->missionItem().setParam1(4.0);
        forwardJump->missionItem().setParam2(-1.0);
        backwardJump->setCommand(MAV_CMD_DO_JUMP);
        backwardJump->missionItem().setParam1(1.0);
        backwardJump->missionItem().setParam2(-1.0);

        QCOMPARE(_missionController->flightWalk(), QList<int>({0, 1, 2, 4, 5}));
        const double expectedLoopDistance = 2.0 * (a.distanceTo(c) + c.distanceTo(a));
        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QVERIFY_TRUE_WAIT(_missionController->endlessLoopTime() > 0.0, TestTimeout::mediumMs());
    } else if (scenario == 1 || scenario == 2) {
        SimpleMissionItem* land = nullptr;
        SimpleMissionItem* jump = nullptr;
        double expectedLoopDistance = 0.0;
        if (scenario == 1) {
            // H, A, LAND, B, J(A, -1): LAND -> B is a discontinuity, but the
            // post-LAND B -> A return leg still contributes distance.
            const QGeoCoordinate landCoordinate = home.atDistanceAndAzimuth(150.0, 0.0);
            _missionController->insertSimpleMissionItem(a, 1);
            land = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(landCoordinate, 2));
            _missionController->insertSimpleMissionItem(b, 3);
            jump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
            expectedLoopDistance = a.distanceTo(landCoordinate) + b.distanceTo(a);
        } else {
            // The target is after LAND. Both A -> B and B -> A contribute distance,
            // while all post-LAND flight time remains suppressed.
            land = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(50.0, 0.0), 1));
            _missionController->insertSimpleMissionItem(a, 2);
            _missionController->insertSimpleMissionItem(b, 3);
            jump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
            expectedLoopDistance = 2.0 * a.distanceTo(b);
        }
        QVERIFY(land && jump);
        land->setCommand(MAV_CMD_NAV_LAND);
        jump->setCommand(MAV_CMD_DO_JUMP);
        jump->missionItem().setParam1(scenario == 1 ? 1.0 : 2.0);
        jump->missionItem().setParam2(-1.0);

        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        if (scenario == 2) {
            QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
        }
    } else if (scenario == 3) {
        // RTL ends the walk before B and the jump, so neither can add a spurious loop.
        _missionController->insertSimpleMissionItem(a, 1);
        SimpleMissionItem* rtl = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home, 2));
        _missionController->insertSimpleMissionItem(b, 3);
        SimpleMissionItem* jump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
        QVERIFY(rtl && jump);
        rtl->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);
        jump->setCommand(MAV_CMD_DO_JUMP);
        jump->missionItem().setParam1(1.0);
        jump->missionItem().setParam2(-1.0);

        QVERIFY_TRUE_WAIT(_missionController->missionTime() > 0.0, TestTimeout::mediumMs());
        QVERIFY_TRUE_WAIT(qAbs(_missionController->missionProfileDistance() - home.distanceTo(a)) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QCOMPARE(_missionController->missionTotalDistance(), 0.0);
        QCOMPARE(_missionController->endlessLoopDistance(), 0.0);
        QCOMPARE(_missionController->endlessLoopTime(), 0.0);

        TerrainProfile profile;
        profile.setMissionController(_missionController);
        QLineSeries terrainSeries;
        QLineSeries flightSeries;
        QLineSeries missingSeries;
        QLineSeries collisionSeries;
        profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);
        QVERIFY(flightSeries.count() > 0);
        QCOMPARE_FUZZY(flightSeries.at(flightSeries.count() - 1).x(), home.distanceTo(a), kCoordToleranceMeters);
    } else if (scenario == 4) {
        // Each endless jump contributes one cyclic iteration, including the backward jump's
        // target-to-jump segment.
        SimpleMissionItem* forwardJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 1));
        _missionController->insertSimpleMissionItem(a, 2);
        _missionController->insertSimpleMissionItem(b, 3);
        SimpleMissionItem* backwardJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
        QVERIFY(forwardJump && backwardJump);
        forwardJump->setCommand(MAV_CMD_DO_JUMP);
        forwardJump->missionItem().setParam1(3.0);
        forwardJump->missionItem().setParam2(-1.0);
        backwardJump->setCommand(MAV_CMD_DO_JUMP);
        backwardJump->missionItem().setParam1(2.0);
        backwardJump->missionItem().setParam2(-1.0);

        QCOMPARE(_missionController->flightWalk(), QList<int>({0, 1, 3, 4, 2, 3, 4}));
        const double expectedLoopDistance = 2.0 * a.distanceTo(b);
        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QVERIFY_TRUE_WAIT(_missionController->endlessLoopTime() > 0.0, TestTimeout::mediumMs());
    } else if (scenario == 5) {
        // The jump skips B. A's cached segment goes to B in list order, but RTL must return from
        // A directly to home, matching missionProfileDistance.
        SimpleMissionItem* aItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 1));
        SimpleMissionItem* jump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 2));
        const QGeoCoordinate nearHome = home.atDistanceAndAzimuth(0.9, 90.0);
        _missionController->insertSimpleMissionItem(nearHome, 3);
        SimpleMissionItem* rtl = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home, 4));
        QVERIFY(aItem && jump && rtl);
        jump->setCommand(MAV_CMD_DO_JUMP);
        jump->missionItem().setParam1(4.0);
        jump->missionItem().setParam2(1.0);
        rtl->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);

        QVERIFY_TRUE_WAIT(aItem->simpleFlightPathSegment() != nullptr, TestTimeout::mediumMs());
        QCOMPARE(_missionController->flightWalk(), QList<int>({0, 1, 2, 4}));
        const double expectedDistance = home.distanceTo(a);
        QVERIFY_TRUE_WAIT(qAbs(_missionController->missionProfileDistance() - expectedDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());

        TerrainProfile profile;
        profile.setMissionController(_missionController);
        QLineSeries terrainSeries;
        QLineSeries flightSeries;
        QLineSeries missingSeries;
        QLineSeries collisionSeries;
        profile.updateSeries(&terrainSeries, &flightSeries, &missingSeries, &collisionSeries);
        QVERIFY(flightSeries.count() > 0);
        QCOMPARE_FUZZY(flightSeries.at(flightSeries.count() - 1).x(), expectedDistance, kCoordToleranceMeters);
    } else if (scenario == 6) {
        // The finite jump is exhausted on the second pass, so the mission terminates even though
        // the bounded walk revisits the endless jump.
        _missionController->insertSimpleMissionItem(a, 1);
        _missionController->insertSimpleMissionItem(b, 2);
        SimpleMissionItem* endlessJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 3));
        SimpleMissionItem* finiteJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
        QVERIFY(endlessJump && finiteJump);
        endlessJump->setCommand(MAV_CMD_DO_JUMP);
        endlessJump->missionItem().setParam1(4.0);
        endlessJump->missionItem().setParam2(-1.0);
        finiteJump->setCommand(MAV_CMD_DO_JUMP);
        finiteJump->missionItem().setParam1(1.0);
        finiteJump->missionItem().setParam2(1.0);

        QVERIFY_TRUE_WAIT(_missionController->missionTotalDistance() > 0.0, TestTimeout::mediumMs());
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopDistance(), 0.0, TestTimeout::mediumMs());
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
    } else if (scenario == 7) {
        // A home-target iteration synthesizes the outbound home leg and the post-LAND return leg.
        // Both contribute distance, but no additional flight time.
        const QGeoCoordinate landCoordinate = home.atDistanceAndAzimuth(50.0, 0.0);
        SimpleMissionItem* land = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(landCoordinate, 1));
        _missionController->insertSimpleMissionItem(a, 2);
        SimpleMissionItem* jump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 3));
        QVERIFY(land && jump);
        land->setCommand(MAV_CMD_NAV_LAND);
        jump->setCommand(MAV_CMD_DO_JUMP);
        jump->missionItem().setParam1(0.0);
        jump->missionItem().setParam2(-1.0);

        const double expectedLoopDistance = home.distanceTo(landCoordinate) + a.distanceTo(home);
        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
    } else if (scenario == 8) {
        // The actual cycle is home -> forward jump -> backward jump -> home. B is only reached
        // by the bounded display walk, after the endless jumps have fallen through.
        SimpleMissionItem* forwardJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 1));
        _missionController->insertSimpleMissionItem(b, 2);
        SimpleMissionItem* backwardJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 3));
        QVERIFY(forwardJump && backwardJump);
        forwardJump->setCommand(MAV_CMD_DO_JUMP);
        forwardJump->missionItem().setParam1(3.0);
        forwardJump->missionItem().setParam2(-1.0);
        backwardJump->setCommand(MAV_CMD_DO_JUMP);
        backwardJump->missionItem().setParam1(0.0);
        backwardJump->missionItem().setParam2(-1.0);

        QCOMPARE(_missionController->flightWalk(), QList<int>({0, 1, 3}));
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopDistance(), 0.0, TestTimeout::mediumMs());
    } else if (scenario == 9) {
        // Once the finite forward jump is exhausted, the endless iteration is A -> B -> A.
        // The first target-to-jump segment is incomplete; the stabilized repeated visit is not.
        _missionController->insertSimpleMissionItem(a, 1);
        SimpleMissionItem* finiteJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 2));
        SimpleMissionItem* skippedItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 3));
        SimpleMissionItem* endlessJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(b, 4));
        QVERIFY(finiteJump && skippedItem && endlessJump);
        finiteJump->setCommand(MAV_CMD_DO_JUMP);
        finiteJump->missionItem().setParam1(4.0);
        finiteJump->missionItem().setParam2(1.0);
        endlessJump->setCommand(MAV_CMD_DO_JUMP);
        endlessJump->missionItem().setParam1(1.0);
        endlessJump->missionItem().setParam2(-1.0);

        const double expectedLoopDistance = 2.0 * a.distanceTo(b);
        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QVERIFY_TRUE_WAIT(_missionController->endlessLoopTime() > 0.0, TestTimeout::mediumMs());
        QCOMPARE(skippedItem->altDifference(), 0.0);
        QVERIFY(qIsNaN(skippedItem->missionVehicleYaw()));
    } else if (scenario == 10) {
        // The finite forward jump is exhausted before the endless loop stabilizes. Cost
        // reconstruction must use repeated post-LAND cycles, not the initial home visit.
        const QGeoCoordinate landCoordinate = home.atDistanceAndAzimuth(50.0, 0.0);
        SimpleMissionItem* finiteJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 1));
        SimpleMissionItem* land = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(landCoordinate, 2));
        SimpleMissionItem* waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 3));
        SimpleMissionItem* endlessJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 4));
        QVERIFY(finiteJump && land && waypoint && endlessJump);
        finiteJump->setCommand(MAV_CMD_DO_JUMP);
        finiteJump->missionItem().setParam1(4.0);
        finiteJump->missionItem().setParam2(1.0);
        land->setCommand(MAV_CMD_NAV_LAND);
        endlessJump->setCommand(MAV_CMD_DO_JUMP);
        endlessJump->missionItem().setParam1(0.0);
        endlessJump->missionItem().setParam2(-1.0);

        const double expectedLoopDistance = home.distanceTo(landCoordinate) + a.distanceTo(home);
        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
    } else if (scenario == 11) {
        // Two endless jumps share a cycle which stabilizes only after the finite jump and LAND.
        SimpleMissionItem* firstJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 1));
        SimpleMissionItem* finiteJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 2));
        SimpleMissionItem* land = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(50.0, 0.0), 3));
        SimpleMissionItem* lastJump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 4));
        QVERIFY(firstJump && finiteJump && land && lastJump);
        firstJump->setCommand(MAV_CMD_DO_JUMP);
        firstJump->missionItem().setParam1(2.0);
        firstJump->missionItem().setParam2(-1.0);
        finiteJump->setCommand(MAV_CMD_DO_JUMP);
        finiteJump->missionItem().setParam1(4.0);
        finiteJump->missionItem().setParam2(1.0);
        land->setCommand(MAV_CMD_NAV_LAND);
        lastJump->setCommand(MAV_CMD_DO_JUMP);
        lastJump->missionItem().setParam1(0.0);
        lastJump->missionItem().setParam2(-1.0);

        QVERIFY_TRUE_WAIT(_missionController->endlessLoopDistance() > 0.0, TestTimeout::mediumMs());
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
    } else if (scenario == 12) {
        // LAND terminates the flight path, so the jump back to A has no return leg.
        const QGeoCoordinate landCoordinate = home.atDistanceAndAzimuth(150.0, 0.0);
        _missionController->insertSimpleMissionItem(a, 1);
        SimpleMissionItem* land = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(landCoordinate, 2));
        SimpleMissionItem* jump = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(a, 3));
        QVERIFY(land && jump);
        land->setCommand(MAV_CMD_NAV_LAND);
        jump->setCommand(MAV_CMD_DO_JUMP);
        jump->missionItem().setParam1(1.0);
        jump->missionItem().setParam2(-1.0);

        const double expectedLoopDistance = a.distanceTo(landCoordinate);
        QVERIFY_TRUE_WAIT(qAbs(_missionController->endlessLoopDistance() - expectedLoopDistance) < kCoordToleranceMeters, TestTimeout::mediumMs());
        QCOMPARE_TRUE_WAIT(_missionController->endlessLoopTime(), 0.0, TestTimeout::mediumMs());
    }
}

void MissionControllerTest::_testMissionReposition()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);

    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    const QGeoCoordinate wp1 = home.atDistanceAndAzimuth(150.0, 15.0);
    const QGeoCoordinate wp2 = home.atDistanceAndAzimuth(320.0, 120.0);
    _missionController->insertSimpleMissionItem(wp1, 1);
    _missionController->insertSimpleMissionItem(wp2, 2);

    SimpleMissionItem* item1 = _missionController->visualItems()->value<SimpleMissionItem*>(1);
    SimpleMissionItem* item2 = _missionController->visualItems()->value<SimpleMissionItem*>(2);
    QVERIFY(item1);
    QVERIFY(item2);

    const double oldHomeAlt = settingsItem->editableAlt();
    const double oldAlt1 = item1->editableAlt();
    const double oldAlt2 = item2->editableAlt();

    const QGeoCoordinate newHome = home.atDistanceAndAzimuth(200.0, 65.0);
    const QGeoCoordinate expectedWp1 = newHome.atDistanceAndAzimuth(home.distanceTo(wp1), home.azimuthTo(wp1));
    const QGeoCoordinate expectedWp2 = newHome.atDistanceAndAzimuth(home.distanceTo(wp2), home.azimuthTo(wp2));
    _missionController->repositionMission(newHome, true, true);
    QVERIFY_TRUE_WAIT((settingsItem->coordinate().distanceTo(newHome) <= kCoordToleranceMeters) && (item1->coordinate().distanceTo(expectedWp1) <= kCoordToleranceMeters) &&
                          (item2->coordinate().distanceTo(expectedWp2) <= kCoordToleranceMeters),
                      TestTimeout::shortMs());

    QCOMPARE_COORDS(settingsItem->coordinate(), newHome, kCoordToleranceMeters);
    QCOMPARE_COORDS(item1->coordinate(), expectedWp1, kCoordToleranceMeters);
    QCOMPARE_COORDS(item2->coordinate(), expectedWp2, kCoordToleranceMeters);
    QCOMPARE_FUZZY(settingsItem->editableAlt(), oldHomeAlt, kAltToleranceMeters);
    QCOMPARE_FUZZY(item1->editableAlt(), oldAlt1, kAltToleranceMeters);
    QCOMPARE_FUZZY(item2->editableAlt(), oldAlt2, kAltToleranceMeters);
}

void MissionControllerTest::_testMissionOffset_data()
{
    QTest::addColumn<int>("planFrame");
    QTest::addColumn<bool>("withTakeoff");

    QTest::newRow("relative plan") << int(QGroundControlQmlGlobal::AltitudeFrameRelative) << false;
    QTest::newRow("mixed plan") << int(QGroundControlQmlGlobal::AltitudeFrameMixed) << false;
    // Takeoff is always relative, so it differs from the plan frame here
    QTest::newRow("absolute plan, relative takeoff") << int(QGroundControlQmlGlobal::AltitudeFrameAbsolute) << true;
}

void MissionControllerTest::_testMissionOffset()
{
    QFETCH(int, planFrame);
    QFETCH(bool, withTakeoff);

    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    _missionController->setGlobalAltitudeFrame(static_cast<QGroundControlQmlGlobal::AltitudeFrame>(planFrame));

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);

    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    if (withTakeoff) {
        QVERIFY(_missionController->insertTakeoffItem(home, -1));
    }
    _missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(150.0, 15.0), -1);
    _missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(320.0, 120.0), -1);

    QList<VisualMissionItem*> items;
    QList<double> oldAlts;
    for (int i = 1; i < _missionController->visualItems()->count(); i++) {
        VisualMissionItem* item = _missionController->visualItems()->value<VisualMissionItem*>(i);
        QVERIFY(item);
        items.append(item);
        oldAlts.append(item->editableAlt());
    }
    QCOMPARE(items.count(), withTakeoff ? 3 : 2);

    const double oldHomeAlt = settingsItem->editableAlt();

    _missionController->offsetMission(0.0, 0.0, 12.0, true, true);

    QCOMPARE_FUZZY(settingsItem->editableAlt(), oldHomeAlt, kAltToleranceMeters);
    for (qsizetype i = 0; i < items.count(); i++) {
        QCOMPARE_FUZZY(items[i]->editableAlt(), oldAlts[i] + 12.0, kAltToleranceMeters);
    }
}

void MissionControllerTest::_testMissionRotate()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);

    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    const QGeoCoordinate wp1 = home.atDistanceAndAzimuth(180.0, 20.0);
    const QGeoCoordinate wp2 = home.atDistanceAndAzimuth(260.0, 135.0);
    _missionController->insertSimpleMissionItem(wp1, 1);
    _missionController->insertSimpleMissionItem(wp2, 2);

    SimpleMissionItem* item1 = _missionController->visualItems()->value<SimpleMissionItem*>(1);
    SimpleMissionItem* item2 = _missionController->visualItems()->value<SimpleMissionItem*>(2);
    QVERIFY(item1);
    QVERIFY(item2);

    const double oldHomeAlt = settingsItem->editableAlt();
    const double oldAlt1 = item1->editableAlt();
    const double oldAlt2 = item2->editableAlt();

    const QGeoCoordinate expectedWp1 = home.atDistanceAndAzimuth(home.distanceTo(wp1), home.azimuthTo(wp1) + 90.0);
    const QGeoCoordinate expectedWp2 = home.atDistanceAndAzimuth(home.distanceTo(wp2), home.azimuthTo(wp2) + 90.0);

    _missionController->rotateMission(90.0, true, true);
    QVERIFY_TRUE_WAIT((settingsItem->coordinate().distanceTo(home) <= kCoordToleranceMeters) && (item1->coordinate().distanceTo(expectedWp1) <= kCoordToleranceMeters) &&
                          (item2->coordinate().distanceTo(expectedWp2) <= kCoordToleranceMeters),
                      TestTimeout::shortMs());

    QCOMPARE_COORDS(settingsItem->coordinate(), home, kCoordToleranceMeters);
    QCOMPARE_COORDS(item1->coordinate(), expectedWp1, kCoordToleranceMeters);
    QCOMPARE_COORDS(item2->coordinate(), expectedWp2, kCoordToleranceMeters);
    QCOMPARE_FUZZY(settingsItem->editableAlt(), oldHomeAlt, kAltToleranceMeters);
    QCOMPARE_FUZZY(item1->editableAlt(), oldAlt1, kAltToleranceMeters);
    QCOMPARE_FUZZY(item2->editableAlt(), oldAlt2, kAltToleranceMeters);
}

void MissionControllerTest::_testMissionTransformsInvalidHome()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);

    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    const QGeoCoordinate wp1 = home.atDistanceAndAzimuth(180.0, 45.0);
    _missionController->insertSimpleMissionItem(wp1, 1);

    SimpleMissionItem* item1 = _missionController->visualItems()->value<SimpleMissionItem*>(1);
    QVERIFY(item1);

    const QGeoCoordinate oldItemCoord = item1->coordinate();
    const double oldItemAlt = item1->editableAlt();

    settingsItem->setCoordinate(QGeoCoordinate());
    QVERIFY_TRUE_WAIT(!settingsItem->coordinate().isValid(), TestTimeout::shortMs());

    // repositionMission and rotateMission require a valid home — they should be no-ops
    expectLogMessage("PlanManager.MissionController", QtWarningMsg, QRegularExpression("Cannot reposition mission while home is invalid"));
    _missionController->repositionMission(home.atDistanceAndAzimuth(100.0, 0.0), true, true);
    verifyExpectedLogMessage();
    expectLogMessage("PlanManager.MissionController", QtWarningMsg, QRegularExpression("Cannot rotate mission while home is invalid"));
    _missionController->rotateMission(45.0, true, true);
    verifyExpectedLogMessage();
    QCOMPARE_COORDS(item1->coordinate(), oldItemCoord, kCoordToleranceMeters);
    QCOMPARE_FUZZY(item1->editableAlt(), oldItemAlt, kAltToleranceMeters);

    // offsetMission does not depend on home — it should still apply
    _missionController->offsetMission(10.0, 5.0, 8.0, true, true);
    QVERIFY(item1->coordinate().distanceTo(oldItemCoord) > kCoordToleranceMeters);
    QCOMPARE_FUZZY(item1->editableAlt(), oldItemAlt + 8.0, kAltToleranceMeters);
}

void MissionControllerTest::_testLoadJsonSectionAvailable()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    _masterController->loadFromFile(":/unittest/SectionTest.plan");
    QmlObjectListModel* visualItems = _missionController->visualItems();
    QVERIFY(visualItems);
    QCOMPARE(visualItems->count(), 5);
    // Check that only waypoint items have camera and speed sections
    for (int i = 1; i < visualItems->count(); i++) {
        SimpleMissionItem* item = visualItems->value<SimpleMissionItem*>(i);
        QVERIFY(item);
        if ((int) item->command() == MAV_CMD_NAV_WAYPOINT) {
            QCOMPARE(item->cameraSection()->available(), true);
            QCOMPARE(item->speedSection()->available(), true);
        } else {
            QCOMPARE(item->cameraSection()->available(), false);
            QCOMPARE(item->speedSection()->available(), false);
        }
    }
}

void MissionControllerTest::_testGlobalAltFrame()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    struct _globalAltFrame_s
    {
        QGroundControlQmlGlobal::AltitudeFrame altFrame;
        MAV_FRAME expectedMavFrame;
    } altFrameTestCases[] = {
        {QGroundControlQmlGlobal::AltitudeFrameRelative, MAV_FRAME_GLOBAL_RELATIVE_ALT},
        {QGroundControlQmlGlobal::AltitudeFrameAbsolute, MAV_FRAME_GLOBAL},
        {QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain, MAV_FRAME_GLOBAL},
        {QGroundControlQmlGlobal::AltitudeFrameTerrain, MAV_FRAME_GLOBAL_TERRAIN_ALT},
    };

    for (const _globalAltFrame_s& testCase : altFrameTestCases) {
        _missionController->removeAll();
        _missionController->setGlobalAltitudeFrame(testCase.altFrame);
        // Use coordinate fixtures
        const QGeoCoordinate start = Coord::zurich();
        _missionController->insertTakeoffItem(start, 1);
        _missionController->insertSimpleMissionItem(start.atDistanceAndAzimuth(100, 0), 2);
        _missionController->insertSimpleMissionItem(start.atDistanceAndAzimuth(200, 0), 3);
        _missionController->insertSimpleMissionItem(start.atDistanceAndAzimuth(300, 0), 4);
        SimpleMissionItem* si = qobject_cast<SimpleMissionItem*>(_missionController->visualItems()->value<VisualMissionItem*>(1));
        QCOMPARE(si->altitudeFrame(), QGroundControlQmlGlobal::AltitudeFrameRelative);
        QCOMPARE(si->missionItem().frame(), MAV_FRAME_GLOBAL_RELATIVE_ALT);
        for (int i = 2; i < _missionController->visualItems()->count(); i++) {
            TEST_DEBUG(QStringLiteral("Validating altitude frame index %1").arg(i));
            SimpleMissionItem* siLoop = qobject_cast<SimpleMissionItem*>(_missionController->visualItems()->value<VisualMissionItem*>(i));
            QCOMPARE(siLoop->altitudeFrame(), testCase.altFrame);
            QCOMPARE(siLoop->missionItem().frame(), testCase.expectedMavFrame);
        }
    }
}

void MissionControllerTest::_testInsertComplexItemFromKML()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    // PolygonAreaTest.kml contains a 4-vertex polygon (5th coordinate is ring closure).
    // polyline.kml contains a LineString; CorridorScan expects a polyline, not a polygon.
    constexpr int kExpectedPolygonVertexCount = 4;
    const QString polygonKml = QStringLiteral(":/unittest/PolygonAreaTest.kml");
    const QString polylineKml = QStringLiteral(":/unittest/polyline.kml");

    // Survey — polygon KML defines the survey area
    VisualMissionItem* surveyVisual = _missionController->insertComplexMissionItemFromKMLOrSHP(SurveyComplexItem::canonicalName, polygonKml, 1, false);
    QVERIFY(surveyVisual);
    SurveyComplexItem* surveyItem = qobject_cast<SurveyComplexItem*>(surveyVisual);
    QVERIFY(surveyItem);
    QCOMPARE(surveyItem->surveyAreaPolygon()->count(), kExpectedPolygonVertexCount);

    // CorridorScan — polyline KML defines the corridor path; corridor polygon is computed from it
    VisualMissionItem* corridorVisual = _missionController->insertComplexMissionItemFromKMLOrSHP(CorridorScanComplexItem::canonicalName, polylineKml, 2, false);
    QVERIFY(corridorVisual);
    CorridorScanComplexItem* corridorItem = qobject_cast<CorridorScanComplexItem*>(corridorVisual);
    QVERIFY(corridorItem);
    QVERIFY(corridorItem->surveyAreaPolygon()->count() > 0);

    // StructureScan — polygon KML defines the structure perimeter
    VisualMissionItem* structureVisual = _missionController->insertComplexMissionItemFromKMLOrSHP(StructureScanComplexItem::canonicalName, polygonKml, 3, false);
    QVERIFY(structureVisual);
    StructureScanComplexItem* structureItem = qobject_cast<StructureScanComplexItem*>(structureVisual);
    QVERIFY(structureItem);
    QCOMPARE(structureItem->structurePolygon()->count(), kExpectedPolygonVertexCount);

    // home + Survey + CorridorScan + StructureScan
    QCOMPARE(_missionController->visualItems()->count(), 4);
}

void MissionControllerTest::_testLoadPlanRoundTripComplexItems()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const QGeoCoordinate center = Coord::zurich();

    // Insert a Survey and a CorridorScan
    VisualMissionItem* surveyVisual = _missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, center, 1, false);
    QVERIFY(surveyVisual);
    QVERIFY(qobject_cast<SurveyComplexItem*>(surveyVisual));

    VisualMissionItem* corridorVisual = _missionController->insertComplexMissionItem(CorridorScanComplexItem::canonicalName, center, 2, false);
    QVERIFY(corridorVisual);
    QVERIFY(qobject_cast<CorridorScanComplexItem*>(corridorVisual));

    // home + Survey + CorridorScan
    QCOMPARE(_missionController->visualItems()->count(), 3);

    // Save to a temporary file, reload, and verify the types survive the round-trip
    const QString planPath = QStringLiteral("%1/test.%2").arg(tempDirPath(), _masterController->fileExtension());
    QVERIFY(_masterController->saveToFile(planPath));

    _missionController->removeAll();
    QCOMPARE(_missionController->visualItems()->count(), 1);  // home only

    _masterController->loadFromFile(planPath);
    QCOMPARE(_missionController->visualItems()->count(), 3);

    QVERIFY(qobject_cast<SurveyComplexItem*>(_missionController->visualItems()->value<VisualMissionItem*>(1)));
    QVERIFY(qobject_cast<CorridorScanComplexItem*>(_missionController->visualItems()->value<VisualMissionItem*>(2)));
}

void MissionControllerTest::_testInsertSurveyAppliesAltFrameInMixedMode()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    _missionController->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameMixed);

    const QGeoCoordinate coord = Coord::zurich();

    // Insert a simple waypoint and force its altitude frame to Absolute
    VisualMissionItem* simpleVisual = _missionController->insertSimpleMissionItem(coord, 1, false);
    QVERIFY(simpleVisual);
    SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(simpleVisual);
    QVERIFY(simpleItem);
    simpleItem->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
    simpleItem->altitude()->setRawValue(150.0);

    // Survey default distanceMode is Relative; inserting after an Absolute item should change it
    QCOMPARE(_missionController->visualItems()->count(), 2);  // home + simple
    VisualMissionItem* surveyVisual = _missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, coord, 2, false);
    QVERIFY(surveyVisual);
    SurveyComplexItem* surveyItem = qobject_cast<SurveyComplexItem*>(surveyVisual);
    QVERIFY(surveyItem);

    QCOMPARE(surveyItem->cameraCalc()->distanceMode(), QGroundControlQmlGlobal::AltitudeFrameAbsolute);
}

void MissionControllerTest::_testInsertNonSurveyComplexItemMixedModeNoCrash()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    _missionController->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameMixed);

    const QGeoCoordinate coord = Coord::zurich();

    // Insert a simple waypoint with Absolute frame to provide altitude context
    VisualMissionItem* simpleVisual = _missionController->insertSimpleMissionItem(coord, 1, false);
    QVERIFY(simpleVisual);
    SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(simpleVisual);
    QVERIFY(simpleItem);
    simpleItem->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);

    // CorridorScan inherits the base-class no-op — distanceMode stays at its default (Relative)
    VisualMissionItem* corridorVisual = _missionController->insertComplexMissionItem(CorridorScanComplexItem::canonicalName, coord, 2, false);
    QVERIFY(corridorVisual);
    CorridorScanComplexItem* corridorItem = qobject_cast<CorridorScanComplexItem*>(corridorVisual);
    QVERIFY(corridorItem);

    QCOMPARE(corridorItem->cameraCalc()->distanceMode(), QGroundControlQmlGlobal::AltitudeFrameRelative);
    QCOMPARE(_missionController->visualItems()->count(), 3);
}

void MissionControllerTest::_testUnitsChangeDoesNotDirtyPlan_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("landingPattern");

    QTest::newRow("PX4 multirotor") << int(MAV_TYPE_QUADROTOR) << false;
    QTest::newRow("PX4 fixed wing") << int(MAV_TYPE_FIXED_WING) << true;
    QTest::newRow("PX4 VTOL") << int(MAV_TYPE_VTOL_TAILSITTER_QUADROTOR) << true;
}

void MissionControllerTest::_testUnitsChangeDoesNotDirtyPlan()
{
    QFETCH(int, vehicleType);
    QFETCH(bool, landingPattern);

    _initForVehicleType(MAV_AUTOPILOT_PX4, static_cast<MAV_TYPE>(vehicleType));

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    QVERIFY(_missionController->insertTakeoffItem(home, 1));
    SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), -1, false));
    QVERIFY(simpleItem);
    QVERIFY(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, home.atDistanceAndAzimuth(400, 0), -1, false));
    QVERIFY(_missionController->insertComplexMissionItem(CorridorScanComplexItem::canonicalName, home.atDistanceAndAzimuth(600, 0), -1, false));
    QVERIFY(_missionController->insertComplexMissionItem(StructureScanComplexItem::canonicalName, home.atDistanceAndAzimuth(800, 0), -1, false));
    VisualMissionItem* const landItem = _missionController->insertLandItem(home.atDistanceAndAzimuth(300, 90), -1, false);
    QVERIFY(landItem);
    QCOMPARE(qobject_cast<LandingComplexItem*>(landItem) != nullptr, landingPattern);
    simpleItem->altitude()->setRawValue(50.0);

    GeoFenceController* const geoFenceController = _masterController->geoFenceController();
    geoFenceController->addInclusionCircle(home.atDistanceAndAzimuth(500, 315), home.atDistanceAndAzimuth(500, 135));
    geoFenceController->addInclusionPolygon(home.atDistanceAndAzimuth(800, 315), home.atDistanceAndAzimuth(800, 135));
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    rallyPointController->addPoint(home.atDistanceAndAzimuth(100, 180));
    // A PX4 rally point asks for its terrain altitude, whose answer dirties it: settled first, so it can't land after
    // the reset below.
    QTRY_VERIFY_WITH_TIMEOUT(!rallyPointController->terrainQueryPending(), TestTimeout::longMs());
    QCoreApplication::processEvents();

    _missionController->setDirty(false);
    geoFenceController->setDirty(false);
    rallyPointController->setDirty(false);
    QCoreApplication::processEvents();
    QVERIFY(!_missionController->dirty());
    QVERIFY(!geoFenceController->dirty());
    QVERIFY(!rallyPointController->dirty());

    UnitsSettings* const unitsSettings = SettingsManager::instance()->unitsSettings();
    const bool toFeet = unitsSettings->horizontalDistanceUnits()->rawValue().toUInt() != UnitsSettings::HorizontalDistanceUnitsFeet;
    unitsSettings->horizontalDistanceUnits()->setRawValue(toFeet ? UnitsSettings::HorizontalDistanceUnitsFeet : UnitsSettings::HorizontalDistanceUnitsMeters);
    unitsSettings->verticalDistanceUnits()->setRawValue(toFeet ? UnitsSettings::VerticalDistanceUnitsFeet : UnitsSettings::VerticalDistanceUnitsMeters);
    unitsSettings->areaUnits()->setRawValue(toFeet ? UnitsSettings::AreaUnitsSquareFeet : UnitsSettings::AreaUnitsSquareMeters);
    unitsSettings->speedUnits()->setRawValue(toFeet ? UnitsSettings::SpeedUnitsFeetPerSecond : UnitsSettings::SpeedUnitsMetersPerSecond);
    QCoreApplication::processEvents();

    QCOMPARE_FUZZY(simpleItem->altitude()->cookedValue().toDouble(), toFeet ? 164.042 : 50.0, 1e-3);
    QVERIFY(!_missionController->dirty());
    QVERIFY(!geoFenceController->dirty());
    QVERIFY(!rallyPointController->dirty());
}

void MissionControllerTest::_testApplyDefaultMissionAltitudeOfferedOnlyForExistingItems_data()
{
    QTest::addColumn<bool>("mixedFrame");
    QTest::addColumn<bool>("itemBeforeChange");
    QTest::addColumn<QString>("followUp");
    QTest::addColumn<bool>("expectedAvailable");

    QTest::newRow("empty plan") << false << false << "none" << false;
    QTest::newRow("empty plan, item added after change") << false << false << "addItem" << false;
    QTest::newRow("existing items") << false << true << "none" << true;
    QTest::newRow("existing items, item added after change") << false << true << "addItem" << true;
    QTest::newRow("applied") << false << true << "apply" << false;
    QTest::newRow("last item removed") << false << true << "removeItem" << false;
    QTest::newRow("plan cleared") << false << true << "removeAll" << false;
    QTest::newRow("mixed altitude frame") << true << true << "none" << false;
    QTest::newRow("switched to mixed altitude frame") << false << true << "switchToMixed" << false;
}

void MissionControllerTest::_testApplyDefaultMissionAltitudeOfferedOnlyForExistingItems()
{
    QFETCH(bool, mixedFrame);
    QFETCH(bool, itemBeforeChange);
    QFETCH(QString, followUp);
    QFETCH(bool, expectedAvailable);

    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    if (mixedFrame) {
        _missionController->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameMixed);
    }

    const QGeoCoordinate coord = Coord::zurich();
    if (itemBeforeChange) {
        QVERIFY(_missionController->insertSimpleMissionItem(coord, 1, false));
    }
    QVERIFY(!_missionController->applyDefaultMissionAltitudeAvailable());

    Fact* const defaultAltFact = SettingsManager::instance()->appSettings()->defaultMissionItemAltitude();
    defaultAltFact->setRawValue(defaultAltFact->rawValue().toDouble() + 10.0);

    if (followUp == QStringLiteral("addItem")) {
        QVERIFY(_missionController->insertSimpleMissionItem(coord.atDistanceAndAzimuth(100, 0), -1, false));
    } else if (followUp == QStringLiteral("apply")) {
        _missionController->applyDefaultMissionAltitude();
    } else if (followUp == QStringLiteral("removeItem")) {
        _missionController->removeVisualItem(1);
    } else if (followUp == QStringLiteral("removeAll")) {
        _missionController->removeAll();
    } else if (followUp == QStringLiteral("switchToMixed")) {
        _missionController->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameMixed);
    }

    QCOMPARE(_missionController->applyDefaultMissionAltitudeAvailable(), expectedAvailable);
}

void MissionControllerTest::_testApplyDefaultMissionAltitudeSkipsItemsInOtherFrames_data()
{
    QTest::addColumn<QString>("itemType");
    QTest::addColumn<int>("planFrame");
    QTest::addColumn<bool>("itemAbsolute");
    QTest::addColumn<bool>("expectUpdated");

    const int relative = QGroundControlQmlGlobal::AltitudeFrameRelative;
    const int absolute = QGroundControlQmlGlobal::AltitudeFrameAbsolute;

    // Takeoff and structure scan altitudes are always relative
    QTest::newRow("takeoff, relative plan") << "takeoff" << relative << false << true;
    QTest::newRow("takeoff, absolute plan") << "takeoff" << absolute << false << false;
    QTest::newRow("structure scan, relative plan") << "structureScan" << relative << false << true;
    QTest::newRow("structure scan, absolute plan") << "structureScan" << absolute << false << false;
    QTest::newRow("landing pattern, relative plan") << "landing" << relative << false << true;
    QTest::newRow("landing pattern absolute, relative plan") << "landing" << relative << true << false;
    QTest::newRow("survey, relative plan") << "survey" << relative << false << true;
    QTest::newRow("survey absolute, relative plan") << "survey" << relative << true << false;
}

void MissionControllerTest::_testApplyDefaultMissionAltitudeSkipsItemsInOtherFrames()
{
    QFETCH(QString, itemType);
    QFETCH(int, planFrame);
    QFETCH(bool, itemAbsolute);
    QFETCH(bool, expectUpdated);

    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);
    _missionController->setGlobalAltitudeFrame(static_cast<QGroundControlQmlGlobal::AltitudeFrame>(planFrame));

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    const QGeoCoordinate itemCoord = home.atDistanceAndAzimuth(300, 0);

    Fact* altFact = nullptr;
    if (itemType == QStringLiteral("takeoff")) {
        auto* takeoffItem = qobject_cast<TakeoffMissionItem*>(_missionController->insertTakeoffItem(home, 1, false));
        QVERIFY(takeoffItem);
        QCOMPARE(takeoffItem->altitudeFrame(), QGroundControlQmlGlobal::AltitudeFrameRelative);
        altFact = takeoffItem->altitude();
    } else if (itemType == QStringLiteral("structureScan")) {
        auto* structureItem = qobject_cast<StructureScanComplexItem*>(_missionController->insertComplexMissionItem(StructureScanComplexItem::canonicalName, itemCoord, -1, false));
        QVERIFY(structureItem);
        altFact = structureItem->entranceAlt();
    } else if (itemType == QStringLiteral("landing")) {
        auto* landingItem = qobject_cast<LandingComplexItem*>(_missionController->insertLandItem(itemCoord, -1, false));
        QVERIFY(landingItem);
        landingItem->setAltitudesAreRelative(!itemAbsolute);
        altFact = landingItem->finalApproachAltitude();
    } else if (itemType == QStringLiteral("survey")) {
        auto* surveyItem = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, itemCoord, -1, false));
        QVERIFY(surveyItem);
        if (itemAbsolute) {
            surveyItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
        }
        altFact = surveyItem->cameraCalc()->distanceToSurface();
    }
    QVERIFY(altFact);

    Fact* const defaultAltFact = SettingsManager::instance()->appSettings()->defaultMissionItemAltitude();

    const double originalAlt = altFact->rawValue().toDouble();
    const double newDefaultAlt = originalAlt + 37.0;
    defaultAltFact->setRawValue(newDefaultAlt);
    _missionController->applyDefaultMissionAltitude();

    QCOMPARE(altFact->rawValue().toDouble(), expectUpdated ? newDefaultAlt : originalAlt);
}

UT_REGISTER_TEST(MissionControllerTest)
