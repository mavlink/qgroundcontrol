#include "MissionControllerTest.h"

#include <QtCore/QRegularExpression>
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

bool gradientMatches(double actual, double expected)
{
    return qIsNaN(expected) ? qIsNaN(actual) : qAbs(actual - expected) < 0.1;
}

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

void MissionControllerTest::_timeFromStartIsArrivalTime()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate start = Coord::zurich();
    const auto insertWaypoint = [&](double distance, int index) {
        return qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(start.atDistanceAndAzimuth(distance, 0), index));
    };
    _missionController->setHomePosition(start);
    SimpleMissionItem* const wp1 = insertWaypoint(0, 1);
    SimpleMissionItem* const wp2 = insertWaypoint(300, 2);
    SimpleMissionItem* const wp3 = insertWaypoint(800, 3);
    SimpleMissionItem* const land = insertWaypoint(1000, 4);
    SimpleMissionItem* const afterLand = insertWaypoint(1200, 5);
    QVERIFY(wp1 && wp2 && wp3 && land && afterLand);
    land->setCommand(MAV_CMD_NAV_LAND);

    constexpr double holdSecs = 20.0;
    wp2->missionItem().setParam1(holdSecs);

    const double speed = _masterController->controllerVehicle()->defaultCruiseSpeed();
    // The hold at wp2 delays the arrival at wp3, not at wp2 itself
    QTRY_COMPARE_WITH_TIMEOUT(wp3->timeFromStart(), (wp3->distanceFromStart() / speed) + holdSecs, TestTimeout::mediumMs());
    QCOMPARE_GT(wp2->distanceFromStart(), 0.0);
    QCOMPARE(wp2->timeFromStart(), wp2->distanceFromStart() / speed);
    QCOMPARE(wp1->timeFromStart(), 0.0);
    QTRY_COMPARE_WITH_TIMEOUT(land->timeFromStart(), _missionController->missionTime(), TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(qIsNaN(afterLand->timeFromStart()), TestTimeout::mediumMs());

    wp2->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);
    QTRY_VERIFY_WITH_TIMEOUT(qIsNaN(wp3->timeFromStart()), TestTimeout::mediumMs());
}

void MissionControllerTest::_timeFromStartIncludesClimbAndSurveyDelay()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    auto* const takeoff = qobject_cast<SimpleMissionItem*>(_missionController->insertTakeoffItem(home, 1));
    const QGeoCoordinate center = home.atDistanceAndAzimuth(400, 0);
    auto* const survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(QStringLiteral("Survey"), center, 2));
    auto* const afterSurvey = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(800, 0), 3));
    QVERIFY(takeoff && survey && afterSurvey);
    survey->surveyAreaPolygon()->appendVertices(QList<QGeoCoordinate>{
        center.atDistanceAndAzimuth(100, 315), center.atDistanceAndAzimuth(100, 45), center.atDistanceAndAzimuth(100, 135), center.atDistanceAndAzimuth(100, 225)});
    survey->hoverAndCapture()->setRawValue(true);
    QTRY_VERIFY_WITH_TIMEOUT(survey->additionalTimeDelay() > 0.0, TestTimeout::mediumMs());

    const double speed = _masterController->controllerVehicle()->defaultHoverSpeed();
    const double ascentSpeed = SettingsManager::instance()->appSettings()->offlineEditingAscentSpeed()->rawValue().toDouble();
    const double climbSecs = takeoff->altitude()->rawValue().toDouble() / ascentSpeed;
    QVERIFY(climbSecs > 0.0);
    const auto afterSurveySecs = [&] { return survey->timeFromStart() + survey->additionalTimeDelay() + ((survey->complexDistance() + afterSurvey->distance()) / speed); };

    QTRY_COMPARE_WITH_TIMEOUT(afterSurvey->timeFromStart(), afterSurveySecs(), TestTimeout::mediumMs());
    QCOMPARE(takeoff->timeFromStart(), climbSecs + (takeoff->distanceFromStart() / speed));
    QCOMPARE(survey->timeFromStart(), climbSecs + (survey->distanceFromStart() / speed));
}

void MissionControllerTest::_gradientRangeCoversForwardFlightLegs_data()
{
    QTest::addColumn<int>("autopilot");
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<int>("firstCommand");
    QTest::addColumn<int>("descentCommand");
    QTest::addColumn<int>("lastCommand");
    QTest::addColumn<bool>("hoverToLast");
    QTest::addColumn<double>("minGradient");
    QTest::addColumn<double>("maxGradient");

    // The legs to the first and last items climb at 45 degrees, those in between climb and descend gently
    constexpr double steep = 45.0;
    const double gentle = qRadiansToDegrees(qAtan(50.0 / 500.0));
    // 50 m over 600 m: a leg passing through a gate, or leaving from above home without a takeoff coordinate
    const double longLeg = qRadiansToDegrees(qAtan(50.0 / 600.0));
    constexpr int px4 = MAV_AUTOPILOT_PX4;
    constexpr int apm = MAV_AUTOPILOT_ARDUPILOTMEGA;
    constexpr int waypoint = MAV_CMD_NAV_WAYPOINT;
    constexpr int loiterToAlt = MAV_CMD_NAV_LOITER_TO_ALT;
    constexpr int gate = MAV_CMD_CONDITION_GATE;
    constexpr int land = MAV_CMD_NAV_LAND;
    constexpr int vtol = MAV_TYPE_VTOL_TAILSITTER_QUADROTOR;

    QTest::newRow("fixed wing waypoints") << px4 << int(MAV_TYPE_FIXED_WING) << waypoint << waypoint << waypoint << false << -gentle << steep;
    QTest::newRow("fixed wing takeoff") << px4 << int(MAV_TYPE_FIXED_WING) << int(MAV_CMD_NAV_TAKEOFF) << waypoint << loiterToAlt << false << -gentle << steep;
    QTest::newRow("loiter to altitude") << px4 << int(MAV_TYPE_FIXED_WING) << waypoint << waypoint << loiterToAlt << false << -gentle << gentle;
    QTest::newRow("after land") << px4 << int(MAV_TYPE_FIXED_WING) << waypoint << int(MAV_CMD_NAV_LAND) << waypoint << false << -gentle << gentle;
    QTest::newRow("VTOL waypoints") << px4 << vtol << waypoint << waypoint << waypoint << false << -gentle << steep;
    QTest::newRow("VTOL vertical takeoff") << px4 << vtol << int(MAV_CMD_NAV_VTOL_TAKEOFF) << waypoint << loiterToAlt << false << -gentle << gentle;
    QTest::newRow("VTOL vertical land") << px4 << vtol << waypoint << waypoint << int(MAV_CMD_NAV_VTOL_LAND) << false << -gentle << gentle;
    QTest::newRow("VTOL land") << px4 << vtol << waypoint << waypoint << land << false << -gentle << gentle;
    QTest::newRow("VTOL transition to hover") << px4 << vtol << waypoint << waypoint << waypoint << true << -gentle << gentle;
    QTest::newRow("gate between waypoints") << px4 << int(MAV_TYPE_FIXED_WING) << waypoint << gate << waypoint << false << longLeg << gentle;
    QTest::newRow("gate before the first waypoint") << px4 << int(MAV_TYPE_FIXED_WING) << gate << waypoint << loiterToAlt << false << -gentle << -gentle;
    QTest::newRow("multirotor") << px4 << int(MAV_TYPE_QUADROTOR) << waypoint << waypoint << waypoint << false << qQNaN() << qQNaN();
    if (apmFirmwareSupported()) {
        constexpr int fixedWing = MAV_TYPE_FIXED_WING;
        QTest::newRow("ArduPilot VTOL takeoff") << apm << vtol << int(MAV_CMD_NAV_VTOL_TAKEOFF) << waypoint << int(MAV_CMD_NAV_VTOL_LAND) << false << -gentle << longLeg;
        QTest::newRow("ArduPilot VTOL land") << apm << vtol << waypoint << waypoint << land << false << -gentle << gentle;
        // The position where a fixed wing completes its climb is unknown
        QTest::newRow("ArduPilot fixed wing takeoff") << apm << fixedWing << int(MAV_CMD_NAV_TAKEOFF) << land << waypoint << false << -gentle << -gentle;
        QTest::newRow("ArduPilot loiter to altitude") << apm << fixedWing << waypoint << waypoint << loiterToAlt << false << -gentle << steep;
        QTest::newRow("ArduPilot altitude change") << apm << fixedWing << int(MAV_CMD_NAV_CONTINUE_AND_CHANGE_ALT) << waypoint << waypoint << false << qQNaN() << qQNaN();
    }
}

void MissionControllerTest::_gradientRangeCoversForwardFlightLegs()
{
    QFETCH(int, autopilot);
    QFETCH(int, vehicleType);
    QFETCH(int, firstCommand);
    QFETCH(int, descentCommand);
    QFETCH(int, lastCommand);
    QFETCH(bool, hoverToLast);
    QFETCH(double, minGradient);
    QFETCH(double, maxGradient);

    _initForVehicleType(static_cast<MAV_AUTOPILOT>(autopilot), static_cast<MAV_TYPE>(vehicleType));

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    struct Leg
    {
        double distance;
        double altitude;
        int command;
    };

    const QList<Leg> legs = {{100, 100, firstCommand}, {600, 150, MAV_CMD_NAV_WAYPOINT}, {1100, 100, descentCommand}, {1200, 200, lastCommand}};
    SimpleMissionItem* lastItem = nullptr;
    for (const Leg& leg : legs) {
        if (hoverToLast && &leg == &legs.last()) {
            auto* const transition = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(QGeoCoordinate(), _missionController->visualItems()->count()));
            QVERIFY(transition);
            transition->setCommand(MAV_CMD_DO_VTOL_TRANSITION);
            transition->missionItem().setParam1(MAV_VTOL_STATE_MC);
        }
        const int index = _missionController->visualItems()->count();
        lastItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(leg.distance, 0), index));
        QVERIFY(lastItem);
        lastItem->setCommand(leg.command);
        lastItem->altitude()->setRawValue(leg.altitude);
    }

    QTRY_VERIFY_WITH_TIMEOUT(qAbs(lastItem->altDifference() - 100.0) < kAltToleranceMeters, TestTimeout::mediumMs());
    QTRY_VERIFY2_WITH_TIMEOUT(
        gradientMatches(_missionController->missionMinGradient(), minGradient), qPrintable(QString::number(_missionController->missionMinGradient())), TestTimeout::mediumMs());
    QTRY_VERIFY2_WITH_TIMEOUT(
        gradientMatches(_missionController->missionMaxGradient(), maxGradient), qPrintable(QString::number(_missionController->missionMaxGradient())), TestTimeout::mediumMs());
}

void MissionControllerTest::_gradientRangeCoversLandingApproach_data()
{
    QTest::addColumn<int>("autopilot");
    QTest::addColumn<bool>("slopeToLoiter");

    QTest::newRow("PX4 loses the height by circling") << int(MAV_AUTOPILOT_PX4) << false;
    if (apmFirmwareSupported()) {
        QTest::newRow("ArduPilot descends on the way to the loiter") << int(MAV_AUTOPILOT_ARDUPILOTMEGA) << true;
    }
}

void MissionControllerTest::_gradientRangeCoversLandingApproach()
{
    QFETCH(int, autopilot);
    QFETCH(bool, slopeToLoiter);

    _initForVehicleType(static_cast<MAV_AUTOPILOT>(autopilot), MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    auto* const wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    auto* const wp2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(600, 0), 2));
    auto* const landing = qobject_cast<LandingComplexItem*>(_missionController->insertLandItem(home.atDistanceAndAzimuth(1500, 0), 3));
    QVERIFY(wp1 && wp2 && landing);
    wp1->altitude()->setRawValue(250);
    wp2->altitude()->setRawValue(200);
    landing->finalApproachAltitude()->setRawValue(50);
    landing->setFinalApproachCoordinate(home.atDistanceAndAzimuth(750, 0));

    const double waypointGradient = qRadiansToDegrees(qAtan(-50.0 / 500.0));
    const auto approachGradient = [landing] { return qRadiansToDegrees(qAtan(landing->altDifference() / landing->distance())); };

    QVERIFY(landing->useLoiterToAlt()->rawValue().toBool());
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(landing->altDifference() + 150.0) < kAltToleranceMeters && approachGradient() < 2 * waypointGradient, TestTimeout::mediumMs());
    QTRY_VERIFY2_WITH_TIMEOUT(gradientMatches(_missionController->missionMinGradient(), slopeToLoiter ? approachGradient() : waypointGradient),
                              qPrintable(QString::number(_missionController->missionMinGradient())), TestTimeout::mediumMs());

    landing->useLoiterToAlt()->setRawValue(false);
    QTRY_VERIFY2_WITH_TIMEOUT(gradientMatches(_missionController->missionMinGradient(), approachGradient()), qPrintable(QString::number(_missionController->missionMinGradient())),
                              TestTimeout::mediumMs());
}

void MissionControllerTest::_gradientRangeNeedsTheAltitudeOfEveryLeg_data()
{
    QTest::addColumn<int>("terrainFrameCommand");
    QTest::addColumn<int>("terrainFrameIndex");
    QTest::addColumn<bool>("knownWithoutTerrain");

    // The known leg after the unknown ones must not bring the range back
    QTest::newRow("counted leg") << int(MAV_CMD_NAV_WAYPOINT) << 2 << false;
    QTest::newRow("left out leg") << int(MAV_CMD_NAV_LOITER_TO_ALT) << 4 << true;
}

void MissionControllerTest::_gradientRangeNeedsTheAltitudeOfEveryLeg()
{
    QFETCH(int, terrainFrameCommand);
    QFETCH(int, terrainFrameIndex);
    QFETCH(bool, knownWithoutTerrain);

    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    for (int i = 1; i <= 4; i++) {
        QVERIFY(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(500 * i, 0), i));
    }
    auto* const terrainItem = _missionController->visualItems()->value<SimpleMissionItem*>(terrainFrameIndex);
    QVERIFY(terrainItem);
    terrainItem->setCommand(terrainFrameCommand);
    terrainItem->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameTerrain);

    // The recalculation is already queued, while the terrain is only requested after a delay
    QSignalSpy gradientRangeSpy(_missionController, &MissionController::missionGradientRangeChanged);
    QVERIFY(gradientRangeSpy.wait(TestTimeout::mediumMs()));
    QVERIFY(qIsNaN(terrainItem->amslEntryAlt()));
    QCOMPARE(!qIsNaN(_missionController->missionMinGradient()), knownWithoutTerrain);
    QCOMPARE(!qIsNaN(_missionController->missionMaxGradient()), knownWithoutTerrain);

    QTRY_VERIFY_WITH_TIMEOUT(!qIsNaN(terrainItem->amslEntryAlt()), TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(!qIsNaN(_missionController->missionMinGradient()) && !qIsNaN(_missionController->missionMaxGradient()), TestTimeout::mediumMs());
}

void MissionControllerTest::_gradientRangeFollowsTakeoffAltitude()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_VTOL_TAILSITTER_QUADROTOR);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    // Changing the command of a waypoint does not create a TakeoffMissionItem
    auto* const takeoff = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home, 1));
    auto* const waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(500, 0), 2));
    QVERIFY(takeoff && waypoint);
    takeoff->setCommand(MAV_CMD_NAV_VTOL_TAKEOFF);
    takeoff->altitude()->setRawValue(100);
    waypoint->altitude()->setRawValue(150);

    // The arrival of the terrain heights recalculates the range as well
    const auto* const settingsItem = _missionController->visualItems()->value<VisualMissionItem*>(0);
    QTRY_VERIFY_WITH_TIMEOUT(!qIsNaN(waypoint->terrainAltitude()) && !qIsNaN(settingsItem->terrainAltitude()), TestTimeout::mediumMs());
    const double climb = qRadiansToDegrees(qAtan(50.0 / 500.0));
    QTRY_VERIFY2_WITH_TIMEOUT(
        gradientMatches(_missionController->missionMaxGradient(), climb), qPrintable(QString::number(_missionController->missionMaxGradient())), TestTimeout::mediumMs());

    takeoff->altitude()->setRawValue(150);
    QTRY_VERIFY2_WITH_TIMEOUT(
        gradientMatches(_missionController->missionMaxGradient(), 0), qPrintable(QString::number(_missionController->missionMaxGradient())), TestTimeout::mediumMs());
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
