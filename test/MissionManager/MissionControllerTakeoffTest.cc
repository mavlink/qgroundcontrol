#include "MissionControllerTakeoffTest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtMath>

#include "MissionController.h"
#include "MissionSettingsItem.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "TakeoffMissionItem.h"
#include "TestFixtures.h"
#include "UnitTestCoords.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

using namespace TestFixtures;

void MissionControllerTakeoffTest::_testVTOLTakeoffModes_data()
{
    QTest::addColumn<int>("firmwareType");
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("useMulticopterTakeoff");
    QTest::addColumn<bool>("supportsMulticopterTakeoff");
    QTest::addColumn<int>("expectedCommand");
    QTest::addColumn<bool>("expectedSameLocation");
    QTest::addColumn<int>("expectedWaypointVTOLMode");
    QTest::addColumn<bool>("vehicleHome");

    QTest::newRow("PX4 VTOL default") << int(MAV_AUTOPILOT_PX4) << int(MAV_TYPE_VTOL_TAILSITTER_QUADROTOR) << false << true << int(MAV_CMD_NAV_VTOL_TAKEOFF) << false
                                      << int(QGCMAVLink::VehicleClassFixedWing) << false;
    QTest::newRow("PX4 VTOL multicopter") << int(MAV_AUTOPILOT_PX4) << int(MAV_TYPE_VTOL_TAILSITTER_QUADROTOR) << true << true << int(MAV_CMD_NAV_TAKEOFF) << true
                                          << int(QGCMAVLink::VehicleClassMultiRotor) << false;
    QTest::newRow("PX4 multicopter unchanged") << int(MAV_AUTOPILOT_PX4) << int(MAV_TYPE_QUADROTOR) << false << false << int(MAV_CMD_NAV_TAKEOFF) << true
                                               << int(QGCMAVLink::VehicleClassGeneric) << false;
    QTest::newRow("PX4 fixed wing unchanged") << int(MAV_AUTOPILOT_PX4) << int(MAV_TYPE_FIXED_WING) << false << false << int(MAV_CMD_NAV_TAKEOFF) << false
                                              << int(QGCMAVLink::VehicleClassGeneric) << false;
    QTest::newRow("PX4 VTOL with home from an underway vehicle")
        << int(MAV_AUTOPILOT_PX4) << int(MAV_TYPE_VTOL_TAILSITTER_QUADROTOR) << false << true << int(MAV_CMD_NAV_VTOL_TAKEOFF) << false << int(QGCMAVLink::VehicleClassFixedWing)
        << true;
    QTest::newRow("PX4 fixed wing with home from an underway vehicle")
        << int(MAV_AUTOPILOT_PX4) << int(MAV_TYPE_FIXED_WING) << false << false << int(MAV_CMD_NAV_TAKEOFF) << false << int(QGCMAVLink::VehicleClassGeneric) << true;
}

void MissionControllerTakeoffTest::_testVTOLTakeoffModes()
{
    QFETCH(int, firmwareType);
    QFETCH(int, vehicleType);
    QFETCH(bool, useMulticopterTakeoff);
    QFETCH(bool, supportsMulticopterTakeoff);
    QFETCH(int, expectedCommand);
    QFETCH(bool, expectedSameLocation);
    QFETCH(int, expectedWaypointVTOLMode);
    QFETCH(bool, vehicleHome);

    _initForVehicleType(static_cast<MAV_AUTOPILOT>(firmwareType), static_cast<MAV_TYPE>(vehicleType));

    Vehicle* controllerVehicle = _masterController->controllerVehicle();
    QVERIFY(controllerVehicle);
    QCOMPARE(controllerVehicle->supports()->vtolMulticopterTakeoff(), supportsMulticopterTakeoff);

    QGeoCoordinate home = Coord::zurich();
    if (vehicleHome) {
        Vehicle* const vehicle = _masterController->managerVehicle();
        vehicle->_setHomePosition(home);
        ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
        ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
        vehicle->_setUnderway(true);
        QVERIFY(_missionController->homePositionFromVehicle());
    } else {
        _missionController->setHomePosition(home);
    }
    VisualMissionItem* visualTakeoff = useMulticopterTakeoff ? _missionController->insertVTOLMulticopterTakeoffItem(home, 1) : _missionController->insertTakeoffItem(home, 1);
    QVERIFY(visualTakeoff);

    TakeoffMissionItem* takeoffItem = qobject_cast<TakeoffMissionItem*>(visualTakeoff);
    QVERIFY(takeoffItem);
    QCOMPARE(takeoffItem->mavCommand(), static_cast<MAV_CMD>(expectedCommand));
    QCOMPARE(takeoffItem->launchTakeoffAtSameLocation(), expectedSameLocation);
    // With home already set the takeoff is placed without a map click: on it, or at the climb out point away from it
    QVERIFY2(takeoffItem->coordinate().isValid(), "The takeoff was not placed");
    QCOMPARE(takeoffItem->coordinate().distanceTo(home) < 1.0, expectedSameLocation);
    if (useMulticopterTakeoff) {
        QCOMPARE(takeoffItem->commandName(), QStringLiteral("Multicopter takeoff"));
        QCOMPARE(takeoffItem->commandDescription(), QStringLiteral("Take off vertically and continue the mission in multicopter mode."));
    }

    SimpleMissionItem* waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100.0, 0.0), 2));
    QVERIFY(waypoint);

    if (controllerVehicle->vtol()) {
        QCOMPARE_TRUE_WAIT(waypoint->property("previousVTOLMode").toInt(), expectedWaypointVTOLMode, TestTimeout::mediumMs());
    }
}

void MissionControllerTakeoffTest::_testArduPilotVTOLOrdinaryTakeoffCompatibility()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_VTOL_TAILSITTER_QUADROTOR);

    Vehicle* controllerVehicle = _masterController->controllerVehicle();
    QVERIFY(controllerVehicle);
    QCOMPARE(controllerVehicle->supports()->vtolMulticopterTakeoff(), false);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);

    TakeoffMissionItem* defaultTakeoffItem = qobject_cast<TakeoffMissionItem*>(_missionController->insertTakeoffItem(home, 1));
    QVERIFY(defaultTakeoffItem);
    QCOMPARE(defaultTakeoffItem->mavCommand(), MAV_CMD_NAV_VTOL_TAKEOFF);

    SimpleMissionItem* waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100.0, 0.0), 2));
    QVERIFY(waypoint);
    QCOMPARE_TRUE_WAIT(waypoint->property("previousVTOLMode").toInt(), int(QGCMAVLink::VehicleClassFixedWing), TestTimeout::mediumMs());

    TakeoffMissionItem ordinaryTakeoffItem(MAV_CMD_NAV_TAKEOFF, _masterController.get(), false /* flyView */, settingsItem, false /* forLoad */);
    // ArduPilot NAV_TAKEOFF is altitude-only, so launch and takeoff stay co-located regardless of the PX4 capability
    QCOMPARE(ordinaryTakeoffItem.launchTakeoffAtSameLocation(), true);
}

void MissionControllerTakeoffTest::_testUnsupportedVTOLMulticopterTakeoff()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    _missionController->setHomePosition(Coord::zurich());
    const int initialCount = _missionController->visualItems()->count();

    expectLogMessage("PlanManager.MissionController", QtWarningMsg, QRegularExpression(QStringLiteral("Multicopter takeoff requested for an unsupported vehicle")));
    QVERIFY(!_missionController->insertVTOLMulticopterTakeoffItem(Coord::zurich(), 1));
    verifyExpectedLogMessage();
    QCOMPARE(_missionController->visualItems()->count(), initialCount);
}

void MissionControllerTakeoffTest::_testVTOLMulticopterTakeoffAfterFixedWingTransition()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_VTOL_TAILSITTER_QUADROTOR);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    QVERIFY(_missionController->insertVTOLMulticopterTakeoffItem(home, 1));

    SimpleMissionItem* transitionItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(QGeoCoordinate(), 2));
    QVERIFY(transitionItem);
    transitionItem->setCommand(MAV_CMD_DO_VTOL_TRANSITION);
    transitionItem->missionItem().setParam1(MAV_VTOL_STATE_FW);

    TakeoffMissionItem* takeoffItem = qobject_cast<TakeoffMissionItem*>(_missionController->insertVTOLMulticopterTakeoffItem(home, 3));
    QVERIFY(takeoffItem);

    SimpleMissionItem* waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100.0, 0.0), 4));
    QVERIFY(waypoint);

    QCOMPARE_TRUE_WAIT(takeoffItem->property("previousVTOLMode").toInt(), int(QGCMAVLink::VehicleClassFixedWing), TestTimeout::mediumMs());
    QCOMPARE_TRUE_WAIT(waypoint->property("previousVTOLMode").toInt(), int(QGCMAVLink::VehicleClassMultiRotor), TestTimeout::mediumMs());
}

void MissionControllerTakeoffTest::_testVTOLTakeoffJsonRoundTrip_data()
{
    QTest::addColumn<bool>("useMulticopterTakeoff");
    QTest::addColumn<int>("expectedCommand");

    QTest::newRow("VTOL takeoff") << false << int(MAV_CMD_NAV_VTOL_TAKEOFF);
    QTest::newRow("multicopter takeoff") << true << int(MAV_CMD_NAV_TAKEOFF);
}

void MissionControllerTakeoffTest::_testVTOLTakeoffJsonRoundTrip()
{
    QFETCH(bool, useMulticopterTakeoff);
    QFETCH(int, expectedCommand);

    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_VTOL_TAILSITTER_QUADROTOR);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    VisualMissionItem* visualTakeoff = useMulticopterTakeoff ? _missionController->insertVTOLMulticopterTakeoffItem(home, 1) : _missionController->insertTakeoffItem(home, 1);
    TakeoffMissionItem* takeoffItem = qobject_cast<TakeoffMissionItem*>(visualTakeoff);
    QVERIFY(takeoffItem);
    takeoffItem->setCoordinate(home.atDistanceAndAzimuth(50.0, 0.0));
    QVERIFY(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100.0, 0.0), 2));

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filename = tempDir.filePath(QStringLiteral("VTOLTakeoff.plan"));
    QVERIFY(_masterController->saveToFile(filename));

    _masterController->removeAll();
    _masterController->loadFromFile(filename);

    QmlObjectListModel* visualItems = _missionController->visualItems();
    QCOMPARE(visualItems->count(), 3);
    TakeoffMissionItem* loadedTakeoff = visualItems->value<TakeoffMissionItem*>(1);
    QVERIFY(loadedTakeoff);
    QCOMPARE(loadedTakeoff->mavCommand(), static_cast<MAV_CMD>(expectedCommand));
}

void MissionControllerTakeoffTest::_testAltitudeOnlyTakeoffFromVehicleStandsOnHome()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_QUADROTOR);

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);

    // An ArduCopter takeoff only has an altitude: the vehicle reports its position as 0, 0
    const MissionItem vehicleItem(1, MAV_CMD_NAV_TAKEOFF, MAV_FRAME_GLOBAL_RELATIVE_ALT, 0, 0, 0, 0, 0, 0, 10, true /* autoContinue */, false /* isCurrentItem */);
    const TakeoffMissionItem takeoffItem(vehicleItem, _masterController.get(), false /* flyView */, settingsItem, false /* forLoad */);
    QVERIFY(!takeoffItem.specifiesCoordinate());
    QCOMPARE_LT(takeoffItem.coordinate().distanceTo(home), 1.0);
}

void MissionControllerTakeoffTest::_testTakeoffClimbOutDistanceFollowsItsHeightAboveLaunch_data()
{
    QTest::addColumn<int>("altitudeFrame");
    QTest::addColumn<double>("altitude");
    QTest::addColumn<double>("expectedDistance");

    constexpr double climbHeight = 200.0;
    // The takeoff takes its altitude from the item before it, after it was created
    QTest::newRow("relative altitude") << int(QGroundControlQmlGlobal::AltitudeFrameRelative) << climbHeight << (climbHeight / qTan(qDegreesToRadians(30.0)));
    // An AMSL altitude includes the height of the launch position
    QTest::newRow("AMSL altitude") << int(QGroundControlQmlGlobal::AltitudeFrameAbsolute) << (Coord::zurich().altitude() + climbHeight) << (climbHeight * 1.5);
    // No climb to place the point by: it starts the default distance away, not behind the launch position
    QTest::newRow("relative altitude below the launch position")
        << int(QGroundControlQmlGlobal::AltitudeFrameRelative) << -climbHeight << SettingsManager::instance()->planViewSettings()->vtolTransitionDistance()->rawValue().toDouble();
    QTest::newRow("AMSL altitude below the launch position") << int(QGroundControlQmlGlobal::AltitudeFrameAbsolute) << (Coord::zurich().altitude() - climbHeight)
                                                             << SettingsManager::instance()->planViewSettings()->vtolTransitionDistance()->rawValue().toDouble();
}

void MissionControllerTakeoffTest::_testTakeoffClimbOutDistanceFollowsItsHeightAboveLaunch()
{
    QFETCH(int, altitudeFrame);
    QFETCH(double, altitude);
    QFETCH(double, expectedDistance);

    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = Coord::zurich();
    QVERIFY(!qIsNaN(home.altitude()));
    _missionController->setHomePosition(home);
    QCOMPARE(_missionController->plannedHomePosition().altitude(), home.altitude());

    SimpleMissionItem* waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(500.0, 90.0), 1));
    QVERIFY(waypoint);
    waypoint->setAltitudeFrame(static_cast<QGroundControlQmlGlobal::AltitudeFrame>(altitudeFrame));
    waypoint->altitude()->setRawValue(altitude);

    VisualMissionItem* takeoffItem = _missionController->insertTakeoffItem(home, 2);
    QVERIFY(takeoffItem);
    QCOMPARE(takeoffItem->property("altitude").value<Fact*>()->rawValue().toDouble(), altitude);
    QCOMPARE_LT(qAbs(takeoffItem->coordinate().distanceTo(home) - expectedDistance), 1.0);
    // The climb out point starts north of the launch position
    QCOMPARE_GT(qCos(qDegreesToRadians(home.azimuthTo(takeoffItem->coordinate()))), 0.99);
}

UT_REGISTER_TEST(MissionControllerTakeoffTest, TestLabel::Integration, TestLabel::MissionManager)
