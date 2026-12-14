#include "MissionControllerTest.h"

#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtMath>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "CameraCalc.h"
#include "CorridorScanComplexItem.h"
#include "FlightPathSegment.h"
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
#include "TerrainElevation.h"
#include "TerrainTest.h"
#include "TestFixtures.h"
#include "UnitTestCoords.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

using namespace TestFixtures;

MissionControllerTest::MissionControllerTest() = default;
MissionControllerTest::~MissionControllerTest() = default;

namespace {

// Coordinate checks involve geodesic reconstruction so they use 0.5 m. Altitude
// checks are direct arithmetic, so they use a much tighter 1e-4 m tolerance.
constexpr double kCoordToleranceMeters = 0.5;
constexpr double kAltToleranceMeters = 1e-4;

}  // namespace

void MissionControllerTest::cleanup()
{
    _masterController.reset();
    _missionController = nullptr;
    MissionControllerManagerTest::cleanup();
}

void MissionControllerTest::_initForFirmwareType(MAV_AUTOPILOT firmwareType)
{
    MissionControllerManagerTest::_initForFirmwareType(firmwareType);
    // Master controller pulls offline vehicle info from settings
    SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(firmwareType));
    _masterController = std::make_unique<PlanMasterController>();
    _startMasterController();
}

void MissionControllerTest::_initForVehicleType(MAV_AUTOPILOT firmwareType, MAV_TYPE vehicleType)
{
    _masterController = std::make_unique<PlanMasterController>(firmwareType, vehicleType);
    _startMasterController();
}

void MissionControllerTest::_startMasterController()
{
    _masterController->setFlyView(false);
    _missionController = _masterController->missionController();
    MultiSignalSpy missionControllerSpy;
    QVERIFY(missionControllerSpy.init(_missionController));
    _masterController->start();
    // visualItemsReset should be emitted during start (along with many other signals)
    QVERIFY(missionControllerSpy.waitForSignal("visualItemsReset", TestTimeout::mediumMs()));
    QmlObjectListModel* visualItems = _missionController->visualItems();
    QVERIFY(visualItems);
    // Empty vehicle only has home position
    QCOMPARE(visualItems->count(), 1);
    // Mission Settings should be in first slot
    MissionSettingsItem* settingsItem = visualItems->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    // Offline vehicle, so no home position
    QCOMPARE(settingsItem->coordinate().isValid(), false);
    // Empty mission, so no child items possible
    QCOMPARE(settingsItem->childItems()->count(), 0);
    // No waypoint lines
    QmlObjectListModel* simpleFlightPathSegments = _missionController->simpleFlightPathSegments();
    QVERIFY(simpleFlightPathSegments);
    QCOMPARE(simpleFlightPathSegments->count(), 0);
}

void MissionControllerTest::_testVTOLTakeoffModes_data()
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

void MissionControllerTest::_testVTOLTakeoffModes()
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

void MissionControllerTest::_testArduPilotVTOLOrdinaryTakeoffCompatibility()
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

void MissionControllerTest::_testUnsupportedVTOLMulticopterTakeoff()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    _missionController->setHomePosition(Coord::zurich());
    const int initialCount = _missionController->visualItems()->count();

    expectLogMessage("PlanManager.MissionController", QtWarningMsg, QRegularExpression(QStringLiteral("Multicopter takeoff requested for an unsupported vehicle")));
    QVERIFY(!_missionController->insertVTOLMulticopterTakeoffItem(Coord::zurich(), 1));
    verifyExpectedLogMessage();
    QCOMPARE(_missionController->visualItems()->count(), initialCount);
}

void MissionControllerTest::_testVTOLMulticopterTakeoffAfterFixedWingTransition()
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

void MissionControllerTest::_testVTOLTakeoffJsonRoundTrip_data()
{
    QTest::addColumn<bool>("useMulticopterTakeoff");
    QTest::addColumn<int>("expectedCommand");

    QTest::newRow("VTOL takeoff") << false << int(MAV_CMD_NAV_VTOL_TAKEOFF);
    QTest::newRow("multicopter takeoff") << true << int(MAV_CMD_NAV_TAKEOFF);
}

void MissionControllerTest::_testVTOLTakeoffJsonRoundTrip()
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

void MissionControllerTest::_testAltitudeOnlyTakeoffFromVehicleStandsOnHome()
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

void MissionControllerTest::_testTakeoffClimbOutDistanceFollowsItsHeightAboveLaunch_data()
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

void MissionControllerTest::_testTakeoffClimbOutDistanceFollowsItsHeightAboveLaunch()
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

void MissionControllerTest::_testInsertValidityHomePositionGating()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    auto boolProperty = [this](const char* name) {
        const QVariant value = _missionController->property(name);
        return value.isValid() && value.toBool();
    };

    // All insert validity properties must exist
    QVERIFY(_missionController->property("isInsertTakeoffValid").isValid());
    QVERIFY(_missionController->property("isInsertLandValid").isValid());
    QVERIFY(_missionController->property("isInsertROIValid").isValid());
    QVERIFY(_missionController->property("flyThroughCommandsAllowed").isValid());

    // No home position set: no inserts are valid
    QCOMPARE(_missionController->homePositionSet(), false);
    QCOMPARE(boolProperty("isInsertTakeoffValid"), false);
    QCOMPARE(boolProperty("isInsertLandValid"), false);
    QCOMPARE(boolProperty("isInsertROIValid"), false);
    QCOMPARE(boolProperty("flyThroughCommandsAllowed"), false);

    // Home position set, empty plan: only takeoff insert is valid
    _missionController->setHomePosition(Coord::zurich());
    QCOMPARE(_missionController->homePositionSet(), true);
    QCOMPARE(boolProperty("isInsertTakeoffValid"), true);
    QCOMPARE(boolProperty("isInsertLandValid"), false);
    QCOMPARE(boolProperty("isInsertROIValid"), false);
    QCOMPARE(boolProperty("flyThroughCommandsAllowed"), false);

    // Takeoff added: takeoff no longer valid, everything else is
    QVERIFY(_missionController->insertTakeoffItem(Coord::zurich(), 1, true /* makeCurrentItem */));
    QCOMPARE(boolProperty("isInsertTakeoffValid"), false);
    QCOMPARE(boolProperty("isInsertLandValid"), true);
    QCOMPARE(boolProperty("isInsertROIValid"), true);
    QCOMPARE(boolProperty("flyThroughCommandsAllowed"), true);
}

void MissionControllerTest::_testHomePositionFromUnderwayVehicleIsNotMovable()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    Vehicle* const vehicle = _masterController->managerVehicle();
    QGeoCoordinate vehicleHome(47.3977, 8.5456, 488.0);
    vehicle->_setHomePosition(vehicleHome);
    const QGeoCoordinate plannedHome = vehicleHome.atDistanceAndAzimuth(200.0, 180.0);
    _missionController->setHomePosition(plannedHome);

    auto* const takeoffItem = qobject_cast<TakeoffMissionItem*>(_missionController->insertTakeoffItem(plannedHome, 1));
    QVERIFY(takeoffItem);
    QVERIFY(takeoffItem->launchTakeoffAtSameLocation());

    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
    vehicle->_setUnderway(true);

    QVERIFY(_missionController->property("homePositionFromVehicle").toBool());
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
    QCOMPARE_COORDS(takeoffItem->coordinate(), vehicleHome, kCoordToleranceMeters);

    _missionController->setHomePosition(Coord::zurich());
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);

    const QGeoCoordinate waypoint = vehicleHome.atDistanceAndAzimuth(100.0, 90.0);
    auto* const waypointItem = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(waypoint, -1));
    QVERIFY(waypointItem);

    const QGeoCoordinate movedHome = vehicleHome.atDistanceAndAzimuth(300.0, 45.0);
    const QGeoCoordinate expectedWaypoint = movedHome.atDistanceAndAzimuth(vehicleHome.distanceTo(waypoint), vehicleHome.azimuthTo(waypoint));
    _missionController->repositionMission(movedHome, true, true);
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
    QCOMPARE_COORDS(waypointItem->coordinate(), expectedWaypoint, kCoordToleranceMeters);

    const QGeoCoordinate offsetWaypoint = expectedWaypoint.atDistanceAndAzimuth(25.0, 90.0);
    _missionController->offsetMission(25.0, 0.0, 0.0, true, true);
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
    QCOMPARE_COORDS(waypointItem->coordinate(), offsetWaypoint, kCoordToleranceMeters);

    takeoffItem->setCoordinate(movedHome);
    QCOMPARE_COORDS(takeoffItem->coordinate(), vehicleHome, kCoordToleranceMeters);
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
    QVERIFY(takeoffItem->setProperty("launchCoordinate", QVariant::fromValue(movedHome)));
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);

    QVERIFY(takeoffItem->setProperty("launchTakeoffAtSameLocation", false));
    takeoffItem->setCoordinate(movedHome);
    QCOMPARE_COORDS(takeoffItem->coordinate(), movedHome, kCoordToleranceMeters);
    QVERIFY(takeoffItem->setProperty("launchTakeoffAtSameLocation", true));
    QCOMPARE_COORDS(takeoffItem->coordinate(), vehicleHome, kCoordToleranceMeters);
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);

    vehicle->_setUnderway(false);
    QVERIFY(!_missionController->property("homePositionFromVehicle").toBool());
    _missionController->setHomePosition(Coord::zurich());
    QCOMPARE(_missionController->plannedHomePosition(), Coord::zurich());
}

void MissionControllerTest::_testPlanLoadKeepsUnderwayVehicleHome_data()
{
    QTest::addColumn<bool>("sameLocation");
    QTest::addColumn<bool>("textFile");
    QTest::addColumn<int>("homeChange");

    QTest::newRow("plan, takeoff at saved home") << true << false << 1;
    QTest::newRow("plan, takeoff away from saved home") << false << false << 1;
    QTest::newRow("waypoints, takeoff at saved home") << true << true << 1;
    QTest::newRow("waypoints, takeoff away from saved home") << false << true << 1;
    QTest::newRow("plan, home unchanged") << true << false << 0;
    QTest::newRow("waypoints, home unchanged") << true << true << 0;
    QTest::newRow("plan, altitude changed") << true << false << 2;
    QTest::newRow("waypoints, altitude changed") << true << true << 2;
}

void MissionControllerTest::_testPlanLoadKeepsUnderwayVehicleHome()
{
    QFETCH(bool, sameLocation);
    QFETCH(bool, textFile);
    QFETCH(int, homeChange);

    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    _missionController->setHomePosition(Coord::zurich());
    auto* const takeoff = qobject_cast<TakeoffMissionItem*>(_missionController->insertTakeoffItem(Coord::zurich(), 1));
    QVERIFY(takeoff);
    QVERIFY(takeoff->specifiesCoordinate());
    if (!sameLocation) {
        QVERIFY(takeoff->setProperty("launchTakeoffAtSameLocation", false));
        takeoff->setCoordinate(Coord::zurich().atDistanceAndAzimuth(200.0, 0.0));
    }
    const QGeoCoordinate savedTakeoff = takeoff->coordinate();

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString planFile = tempDir.filePath(textFile ? QStringLiteral("saved_home.waypoints") : QStringLiteral("saved_home.plan"));
    if (textFile) {
        QFile file(planFile);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream stream(&file);
        stream.setRealNumberPrecision(12);
        stream << "QGC WPL 110\n"
               << "0\t1\t0\t16\t0\t0\t0\t0\t" << Coord::zurich().latitude() << '\t' << Coord::zurich().longitude() << "\t408\t1\n"
               << "1\t0\t3\t22\t0\t0\t0\t0\t" << savedTakeoff.latitude() << '\t' << savedTakeoff.longitude() << "\t50\t1\n";
    } else {
        QVERIFY(_masterController->saveToFile(planFile));
    }

    Vehicle* const vehicle = _masterController->managerVehicle();
    QGeoCoordinate vehicleHome = homeChange == 1 ? QGeoCoordinate(47.5, 8.6, 488.0) : Coord::zurich();
    if (homeChange == 2) {
        vehicleHome.setAltitude(488.0);
    }
    vehicle->_setHomePosition(vehicleHome);
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
    vehicle->_setUnderway(true);

    _masterController->loadFromFile(planFile);
    QVERIFY(_missionController->property("homePositionFromVehicle").toBool());
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
    QCOMPARE(_masterController->dirtyForSave(), homeChange != 0);
    auto* const loadedTakeoff = _missionController->visualItems()->value<TakeoffMissionItem*>(1);
    QVERIFY(loadedTakeoff);
    QCOMPARE(loadedTakeoff->launchTakeoffAtSameLocation(), sameLocation);
    QCOMPARE_COORDS(loadedTakeoff->coordinate(), sameLocation ? vehicleHome : savedTakeoff, kCoordToleranceMeters);

    // The answer to a terrain query made for the vehicle's home can arrive after the vehicle has stopped
    vehicle->_setUnderway(false);
    auto* const settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    emit settingsItem->terrainAltitudeChanged(100.0);
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
}

void MissionControllerTest::_testVehicleMissionDownloadKeepsUnderwayVehicleHome()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    ignoreLogMessage("FirmwarePlugin.ParameterMetaData", QtWarningMsg, QRegularExpression(QStringLiteral("Skipping invalid enum value")));
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    auto* const oldHome = new MissionItem(_missionManager);
    oldHome->setCommand(MAV_CMD_NAV_WAYPOINT);
    oldHome->setSequenceNumber(0);
    oldHome->setParam5(47.0);
    oldHome->setParam6(8.0);
    oldHome->setParam7(400.0);
    auto* const waypoint = new MissionItem(_missionManager);
    waypoint->setCommand(MAV_CMD_NAV_WAYPOINT);
    waypoint->setSequenceNumber(1);
    waypoint->setParam5(47.01);
    waypoint->setParam6(8.01);
    waypoint->setParam7(50.0);
    QSignalSpy sendSpy(_missionManager, &MissionManager::sendComplete);
    _missionManager->writeMissionItems({oldHome, waypoint});
    QVERIFY_SIGNAL_WAIT(sendSpy, TestTimeout::longMs());
    QVERIFY(!sendSpy.last().at(0).toBool());
    QCOMPARE(_missionManager->missionItems().count(), 2);

    Vehicle* const vehicle = _masterController->managerVehicle();
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
    vehicle->sendMavCommand(vehicle->defaultComponentId(), MAV_CMD_NAV_TAKEOFF, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 10.0f);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->underway() && vehicle->homePosition().isValid(), TestTimeout::longMs());
    const QGeoCoordinate vehicleHome = vehicle->homePosition();
    QSignalSpy loadSpy(_missionController, &MissionController::newItemsFromVehicle);
    _masterController->loadFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(loadSpy.count(), 1, TestTimeout::longMs());
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());

    QVERIFY(vehicle->underway());
    QVERIFY(_missionController->homePositionFromVehicle());
    QCOMPARE(_missionController->plannedHomePosition(), vehicleHome);
    QVERIFY(!_masterController->dirtyForSave());
    QCOMPARE(_missionController->visualItems()->count(), 2);
    const auto* const loadedWaypoint = _missionController->visualItems()->value<SimpleMissionItem*>(1);
    QVERIFY(loadedWaypoint);
    QVERIFY_COORDS_NEAR(loadedWaypoint->coordinate(), QGeoCoordinate(47.01, 8.01, 50.0), kCoordToleranceMeters);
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
    const QVariant savedAllowMultiple = allowMultipleLandingPatterns->rawValue();
    const auto restoreGuard = qScopeGuard([allowMultipleLandingPatterns, savedAllowMultiple] { allowMultipleLandingPatterns->setRawValue(savedAllowMultiple); });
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

void MissionControllerTest::_testFlightPathSegmentCacheReuse()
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

void MissionControllerTest::_testSplineWaypointPath()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) wp1(1) spline2(2) spline3(3) wp4(4), zig-zagging so the spline tangents bend the legs
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    SimpleMissionItem* spline2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(100, 90), 2));
    SimpleMissionItem* spline3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(300, 0), 3));
    SimpleMissionItem* wp4 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(400, 0).atDistanceAndAzimuth(100, 90), 4));
    QVERIFY(wp1);
    QVERIFY(spline2);
    QVERIFY(spline3);
    QVERIFY(wp4);
    spline2->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    spline3->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    wp1->altitude()->setRawValue(50.0);
    spline2->altitude()->setRawValue(100.0);

    auto latLon = [](const QGeoCoordinate& coordinate) { return QGeoCoordinate(coordinate.latitude(), coordinate.longitude()); };

    QmlObjectListModel* segments = _missionController->simpleFlightPathSegments();
    QCOMPARE_TRUE_WAIT(segments->count(), 3, TestTimeout::mediumMs());
    QVERIFY(wp1->simpleFlightPathSegment());
    QVERIFY(spline2->simpleFlightPathSegment());
    QVERIFY(spline3->simpleFlightPathSegment());

    // Only legs arriving at a spline waypoint are curved
    QTRY_VERIFY_WITH_TIMEOUT(!wp1->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    QVERIFY(!spline2->simpleFlightPathSegment()->splinePath().isEmpty());
    QVERIFY(spline3->simpleFlightPathSegment()->splinePath().isEmpty());

    // Perpendicular distance of a point from the straight chord between the leg's endpoints
    auto chordDeviation = [](const QGeoCoordinate& from, const QGeoCoordinate& to, const QGeoCoordinate& point) {
        const double chordAzimuth = qDegreesToRadians(from.azimuthTo(to));
        const double pointDistance = from.distanceTo(point);
        const double pointAzimuth = qDegreesToRadians(from.azimuthTo(point));
        return qAbs(pointDistance * std::sin(pointAzimuth - chordAzimuth));
    };

    const QVariantList wp1Path = wp1->simpleFlightPathSegment()->splinePath();
    QVERIFY(wp1Path.count() > 2);
    QCOMPARE(latLon(wp1Path.first().value<QGeoCoordinate>()), wp1->coordinate());
    QCOMPARE(latLon(wp1Path.last().value<QGeoCoordinate>()), spline2->coordinate());
    double maxDeviation = 0;
    for (const QVariant& point : wp1Path) {
        maxDeviation = qMax(maxDeviation, chordDeviation(wp1->coordinate(), spline2->coordinate(), point.value<QGeoCoordinate>()));
    }
    QVERIFY(maxDeviation > 5.0);

    // The curve is 3D: altitude runs from the origin's AMSL to the destination's and is splined in between
    const double originAlt = wp1->amslExitAlt();
    const double destinationAlt = spline2->amslEntryAlt();
    QVERIFY(destinationAlt > originAlt);
    QCOMPARE(wp1Path.first().value<QGeoCoordinate>().altitude(), originAlt);
    QCOMPARE(wp1Path.last().value<QGeoCoordinate>().altitude(), destinationAlt);
    const double middleAlt = wp1Path[wp1Path.count() / 2].value<QGeoCoordinate>().altitude();
    QVERIFY(middleAlt > originAlt);
    QVERIFY(middleAlt < destinationAlt);
    QCOMPARE(_missionController->splinePathFrom(wp1), wp1Path);
    QVERIFY(_missionController->splinePathFrom(spline3).isEmpty());
    QVERIFY(_missionController->splinePathFrom(nullptr).isEmpty());

    // Mission estimates follow the curve: a spline leg counts its arc length, not its chord
    const double wp1LegLength = wp1->simpleFlightPathSegment()->totalDistance();
    QVERIFY(wp1LegLength > wp1->coordinate().distanceTo(spline2->coordinate()) + 1.0);
    QCOMPARE_TRUE_WAIT(spline2->distance(), wp1LegLength, TestTimeout::mediumMs());
    double expectedTotalDistance = 0;
    for (int i = 0; i < segments->count(); i++) {
        expectedTotalDistance += segments->value<FlightPathSegment*>(i)->totalDistance();
    }
    QCOMPARE_TRUE_WAIT(_missionController->missionTotalDistance(), expectedTotalDistance, TestTimeout::mediumMs());

    // A hold time stops the vehicle at the waypoint, so the leg no longer carries velocity through it
    spline2->missionItem().setParam1(5.0);
    QTRY_VERIFY_WITH_TIMEOUT(wp1->simpleFlightPathSegment()->splinePath() != wp1Path, TestTimeout::mediumMs());
    QVERIFY(!wp1->simpleFlightPathSegment()->splinePath().isEmpty());

    // Moving an endpoint re-derives the curve
    const QGeoCoordinate movedCoordinate = home.atDistanceAndAzimuth(300, 0).atDistanceAndAzimuth(50, 270);
    spline3->setCoordinate(movedCoordinate);
    QTRY_COMPARE_WITH_TIMEOUT(latLon(spline2->simpleFlightPathSegment()->splinePath().last().value<QGeoCoordinate>()), spline3->coordinate(), TestTimeout::mediumMs());
    QCOMPARE(spline3->coordinate(), QGeoCoordinate(movedCoordinate.latitude(), movedCoordinate.longitude()));

    // Turning the spline waypoint back into a plain waypoint straightens the leg
    spline2->setCommand(MAV_CMD_NAV_WAYPOINT);
    QTRY_VERIFY_WITH_TIMEOUT(wp1->simpleFlightPathSegment() && wp1->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    QVERIFY(spline2->simpleFlightPathSegment());
    QVERIFY(!spline2->simpleFlightPathSegment()->splinePath().isEmpty());
}

void MissionControllerTest::_testSplineWaypointStraightWhenNotFlownAsSpline_data()
{
    QTest::addColumn<int>("vehicleType");

    QTest::newRow("ArduPlane") << int(MAV_TYPE_FIXED_WING);
    QTest::newRow("ArduRover") << int(MAV_TYPE_GROUND_ROVER);
}

void MissionControllerTest::_testSplineWaypointStraightWhenNotFlownAsSpline()
{
    QFETCH(int, vehicleType);

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, static_cast<MAV_TYPE>(vehicleType));

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    SimpleMissionItem* spline2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(100, 90), 2));
    SimpleMissionItem* spline3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(300, 0), 3));
    QVERIFY(wp1);
    QVERIFY(spline2);
    QVERIFY(spline3);
    QmlObjectListModel* segments = _missionController->simpleFlightPathSegments();
    QSignalSpy segmentsResetSpy(segments, &QAbstractItemModel::modelReset);
    spline2->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    spline3->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    QVERIFY(segmentsResetSpy.wait(TestTimeout::mediumMs()));

    // Only ArduCopter flies NAV_SPLINE_WAYPOINT as a curve, so every leg stays on its chord
    QVERIFY(wp1->simpleFlightPathSegment());
    QVERIFY(spline2->simpleFlightPathSegment());
    for (int i = 0; i < segments->count(); i++) {
        QVERIFY(segments->value<FlightPathSegment*>(i)->splinePath().isEmpty());
    }
    QVERIFY(_missionController->splinePathFrom(wp1).isEmpty());
}

void MissionControllerTest::_testSplineFollowsLoadedPlanVehicleType()
{
    AppSettings* appSettings = SettingsManager::instance()->appSettings();
    appSettings->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(MAV_AUTOPILOT_ARDUPILOTMEGA));
    appSettings->offlineEditingVehicleClass()->setRawValue(QGCMAVLink::VehicleClassMultiRotor);
    _masterController = std::make_unique<PlanMasterController>();
    _startMasterController();

    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    SimpleMissionItem* spline2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(100, 90), 2));
    QVERIFY(wp1);
    QVERIFY(spline2);
    spline2->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    QTRY_VERIFY_WITH_TIMEOUT(!_missionController->splinePathFrom(wp1).isEmpty(), TestTimeout::mediumMs());

    // The same route saved as an ArduPlane plan. Loading it sets the firmware type before the vehicle type, so the
    // offline vehicle keeps the ArduCopter plugin it picked with the old vehicle type.
    QJsonObject plan = _masterController->saveToJson().object();
    QJsonObject mission = plan[PlanMasterController::kJsonMissionObjectKey].toObject();
    mission[QStringLiteral("vehicleType")] = static_cast<int>(MAV_TYPE_FIXED_WING);
    plan[PlanMasterController::kJsonMissionObjectKey] = mission;
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filename = tempDir.filePath(QStringLiteral("SplinePlane.plan"));
    QFile file(filename);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QJsonDocument(plan).toJson()) > 0);
    file.close();

    _masterController->loadFromFile(filename);
    QCOMPARE(_masterController->controllerVehicle()->vehicleType(), MAV_TYPE_FIXED_WING);
    SimpleMissionItem* loadedWp1 = _missionController->visualItems()->value<SimpleMissionItem*>(1);
    QVERIFY(loadedWp1);
    QTRY_VERIFY_WITH_TIMEOUT(loadedWp1->simpleFlightPathSegment(), TestTimeout::mediumMs());
    QVERIFY(_missionController->splinePathFrom(loadedWp1).isEmpty());
}

void MissionControllerTest::_testSplineAfterLandHasNoIncomingVelocity()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) wp1(1) land2(2) wp3(3) spline4(4): no leg is flown from the land item to wp3, so the spline into
    // spline4 must not treat land2 -> wp3 as an incoming direction. With no next item either, it is a straight line.
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    SimpleMissionItem* land2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2));
    SimpleMissionItem* wp3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(100, 90), 3));
    SimpleMissionItem* spline4 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0).atDistanceAndAzimuth(100, 90), 4));
    QVERIFY(wp1);
    QVERIFY(land2);
    QVERIFY(wp3);
    QVERIFY(spline4);
    land2->setCommand(MAV_CMD_NAV_LAND);
    spline4->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);

    QTRY_VERIFY_WITH_TIMEOUT(wp3->simpleFlightPathSegment() && !wp3->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    const QVariantList path = wp3->simpleFlightPathSegment()->splinePath();
    QVERIFY(path.count() > 2);
    double maxDeviation = 0;
    for (const QVariant& point : path) {
        const QGeoCoordinate coord = point.value<QGeoCoordinate>();
        const double chordAzimuth = qDegreesToRadians(wp3->coordinate().azimuthTo(spline4->coordinate()));
        const double pointAzimuth = qDegreesToRadians(wp3->coordinate().azimuthTo(coord));
        maxDeviation = qMax(maxDeviation, qAbs(wp3->coordinate().distanceTo(coord) * std::sin(pointAzimuth - chordAzimuth)));
    }
    QVERIFY(maxDeviation < 0.1);
}

void MissionControllerTest::_testDuplicateSplineWaypointCarriesNoVelocity()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) wp1(1) spline2(2) spline3(3) spline4(4) with spline3 on top of spline2: ArduPilot flies the
    // zero-length leg with no velocity at either end, so nothing is carried into spline4's leg. With no item after
    // spline4 either, that leg is a straight line.
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    const QGeoCoordinate corner = home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(100, 90);
    SimpleMissionItem* spline2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(corner, 2));
    SimpleMissionItem* spline3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(corner, 3));
    SimpleMissionItem* spline4 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0).atDistanceAndAzimuth(100, 90), 4));
    QVERIFY(wp1);
    QVERIFY(spline2);
    QVERIFY(spline3);
    QVERIFY(spline4);
    spline2->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    spline3->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    spline4->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);

    QTRY_VERIFY_WITH_TIMEOUT(spline3->simpleFlightPathSegment() && !spline3->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    QCOMPARE(spline2->simpleFlightPathSegment()->totalDistance(), 0.0);
    const QVariantList path = spline3->simpleFlightPathSegment()->splinePath();
    double maxDeviation = 0;
    for (const QVariant& point : path) {
        const QGeoCoordinate coord = point.value<QGeoCoordinate>();
        const double chordAzimuth = qDegreesToRadians(spline3->coordinate().azimuthTo(spline4->coordinate()));
        const double pointAzimuth = qDegreesToRadians(spline3->coordinate().azimuthTo(coord));
        maxDeviation = qMax(maxDeviation, qAbs(spline3->coordinate().distanceTo(coord) * std::sin(pointAzimuth - chordAzimuth)));
    }
    QVERIFY(maxDeviation < 0.1);
}

void MissionControllerTest::_testSplineAfterComplexItemFollowsItsLastLeg()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) survey(1) spline: the survey's final waypoint has no hold time, so ArduPilot enters the spline along
    // the survey's last generated leg rather than from rest, even when the spline sits off to the side of it. With no
    // turnaround that leg is a whole transect, long enough to visibly steer the spline.
    SurveyComplexItem* survey =
        qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, home.atDistanceAndAzimuth(200, 0), -1, false));
    QVERIFY(survey);
    survey->turnAroundDistance()->setRawValue(0.0);
    const QGeoCoordinate corner = home.atDistanceAndAzimuth(100, 0);
    survey->surveyAreaPolygon()->appendVertex(corner);
    survey->surveyAreaPolygon()->appendVertex(corner.atDistanceAndAzimuth(200, 90));
    survey->surveyAreaPolygon()->appendVertex(corner.atDistanceAndAzimuth(200, 90).atDistanceAndAzimuth(200, 0));
    survey->surveyAreaPolygon()->appendVertex(corner.atDistanceAndAzimuth(200, 0));
    QTRY_VERIFY_WITH_TIMEOUT(!survey->visualTransectPoints().isEmpty(), TestTimeout::mediumMs());
    QVERIFY(!survey->isIncomplete());

    QObject missionItemParent;
    QList<MissionItem*> missionItems;
    survey->appendMissionItems(missionItems, &missionItemParent);
    QList<const MissionItem*> waypoints;
    for (const MissionItem* missionItem : missionItems) {
        if (missionItem->command() == MAV_CMD_NAV_WAYPOINT) {
            waypoints.append(missionItem);
        }
    }
    QVERIFY(waypoints.count() >= 2);
    QCOMPARE(waypoints.last()->param1(), 0.0);
    const QGeoCoordinate approach(waypoints[waypoints.count() - 2]->param5(), waypoints[waypoints.count() - 2]->param6());
    const QGeoCoordinate exit(waypoints.last()->param5(), waypoints.last()->param6());
    const double lastLegAzimuth = approach.azimuthTo(exit);

    SimpleMissionItem* spline =
        qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(survey->exitCoordinate().atDistanceAndAzimuth(100, lastLegAzimuth + 90), -1, false));
    QVERIFY(spline);
    spline->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);

    QTRY_VERIFY_WITH_TIMEOUT(survey->simpleFlightPathSegment() && !survey->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    const QVariantList path = survey->simpleFlightPathSegment()->splinePath();
    QVERIFY(path.count() > 2);
    const QGeoCoordinate start = path[0].value<QGeoCoordinate>();
    const double departureAzimuth = start.azimuthTo(path[1].value<QGeoCoordinate>());
    const double chordAzimuth = start.azimuthTo(spline->coordinate());
    QVERIFY(qAbs(std::remainder(departureAzimuth - lastLegAzimuth, 360.0)) < 15.0);
    QVERIFY(qAbs(std::remainder(departureAzimuth - chordAzimuth, 360.0)) > 60.0);
}

void MissionControllerTest::_testTerrainSplineSamplesJoinEndpoints()
{
    // A terrain-frame spline at a constant 50 m above terrain that rises 100 m: its vertical shape is flat in height
    // above terrain, so the samples must ramp straight between the endpoint AMSL altitudes rather than hold the
    // origin's altitude and jump at the destination
    const QGeoCoordinate origin = Coord::zurich();
    const QList<FlightPathSegment::SplinePoint> points = {
        {.coord = QGeoCoordinate(origin.latitude(), origin.longitude(), 150.0), .navTarget = true, .terrainFrame = true, .aglAlt = 50.0},
        {.coord = QGeoCoordinate(origin.atDistanceAndAzimuth(200, 0).latitude(), origin.atDistanceAndAzimuth(200, 0).longitude(), 250.0),
         .spline = true,
         .navTarget = true,
         .terrainFrame = true,
         .aglAlt = 50.0},
    };

    const QVariantList path = FlightPathSegment::splineSegmentPath(points, 1);
    QVERIFY(path.count() > 2);
    for (int i = 0; i < path.count(); i++) {
        const double rampAlt = 150.0 + ((100.0 * i) / (path.count() - 1));
        QVERIFY2(qAbs(path[i].value<QGeoCoordinate>().altitude() - rampAlt) < 0.01, qPrintable(QString::number(i)));
    }

    // The terrain profile looks the leg up by distance. The curve starts and ends at rest, so distance is not
    // proportional to the curve's parameter: the altitude must be read against the parameter or the constant
    // clearance shows a false bulge.
    FlightPathSegment segment(FlightPathSegment::SegmentTypeTerrainFrame, points[0].coord, 150.0, points[1].coord, 250.0, false /* queryTerrainData */, nullptr);
    segment.setSplinePath(path);
    QCOMPARE(segment.splineParameterAtDistance(0.0), 0.0);
    QCOMPARE(segment.splineParameterAtDistance(segment.totalDistance()), 1.0);
    const double quarterDistance = segment.totalDistance() / 4;
    const double quarterParameter = segment.splineParameterAtDistance(quarterDistance);
    QVERIFY(quarterParameter > 0.3);
    QVERIFY(qAbs(segment.amslAltitudeAtDistance(quarterDistance) - (150.0 + (100.0 * quarterParameter))) < 0.01);
}

void MissionControllerTest::_testNavigationStopBlocksSplineVelocity_data()
{
    QTest::addColumn<bool>("delayAfterSpline");

    // wp1 -> spline -> NAV_DELAY -> wp3: the spline must not aim its exit at wp3
    QTest::newRow("delay after spline") << true;
    // wp1 -> NAV_DELAY -> spline: the velocity arriving at wp1 must not carry into the spline
    QTest::newRow("delay before spline") << false;
}

void MissionControllerTest::_testNavigationStopBlocksSplineVelocity()
{
    QFETCH(bool, delayAfterSpline);

    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // ArduPilot stops at the waypoint before a navigation command with no location. In each layout the only
    // velocity that could bend the spline is the one the delay blocks, so the spline must be a straight line:
    // wp0 -> wp1 runs north, and the spline continues north with wp3 off to the east, or turns east itself.
    const QGeoCoordinate wp1Coord = home.atDistanceAndAzimuth(100, 0);
    const QGeoCoordinate splineCoord = wp1Coord.atDistanceAndAzimuth(100, delayAfterSpline ? 0 : 90);
    int index = 1;
    QVERIFY(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(50, 0), index++));
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(wp1Coord, index++));
    QVERIFY(wp1);
    SimpleMissionItem* delay = nullptr;
    if (!delayAfterSpline) {
        delay = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(wp1Coord, index++));
    }
    SimpleMissionItem* spline = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(splineCoord, index++));
    QVERIFY(spline);
    spline->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    if (delayAfterSpline) {
        delay = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(splineCoord, index++));
        QVERIFY(_missionController->insertSimpleMissionItem(splineCoord.atDistanceAndAzimuth(100, 90), index++));
    }
    QVERIFY(delay);
    delay->setCommand(MAV_CMD_NAV_DELAY);
    QVERIFY(!delay->specifiesCoordinate());

    QCOMPARE_TRUE_WAIT(_missionController->simpleFlightPathSegments()->count(), delayAfterSpline ? 3 : 2, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(wp1->simpleFlightPathSegment() && !wp1->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    double maxDeviation = 0;
    for (const QVariant& point : wp1->simpleFlightPathSegment()->splinePath()) {
        const QGeoCoordinate coord = point.value<QGeoCoordinate>();
        const double offAzimuth = qDegreesToRadians(wp1Coord.azimuthTo(coord) - wp1Coord.azimuthTo(splineCoord));
        maxDeviation = qMax(maxDeviation, qAbs(wp1Coord.distanceTo(coord) * std::sin(offAzimuth)));
    }
    QVERIFY(maxDeviation < 0.1);
}

void MissionControllerTest::_testSplineSampleAltitudeUnknownWithUnknownEndpoint_data()
{
    QTest::addColumn<double>("originAlt");
    QTest::addColumn<double>("destinationAlt");

    QTest::newRow("unknown destination") << 100.0 << qQNaN();
    QTest::newRow("unknown origin") << qQNaN() << 100.0;
}

void MissionControllerTest::_testSplineSampleAltitudeUnknownWithUnknownEndpoint()
{
    QFETCH(double, originAlt);
    QFETCH(double, destinationAlt);

    // An endpoint still waiting on its terrain query has no altitude. The samples in between must then be unknown
    // too, not level at the known endpoint, so the map ramps the leg between the altitudes it displays. The
    // horizontal curve is unaffected.
    const QGeoCoordinate origin = Coord::zurich();
    const QGeoCoordinate destination = origin.atDistanceAndAzimuth(200, 0);
    const QList<FlightPathSegment::SplinePoint> points = {
        {.coord = QGeoCoordinate(origin.latitude(), origin.longitude(), originAlt), .navTarget = true},
        {.coord = QGeoCoordinate(destination.latitude(), destination.longitude(), destinationAlt), .spline = true, .navTarget = true},
    };

    const QVariantList path = FlightPathSegment::splineSegmentPath(points, 1);
    QVERIFY(path.count() > 2);
    for (int i = 1; i < path.count() - 1; i++) {
        const QGeoCoordinate sample = path[i].value<QGeoCoordinate>();
        QVERIFY2(qIsNaN(sample.altitude()), qPrintable(QString::number(i)));
        QVERIFY(sample.isValid());
    }
}

void MissionControllerTest::_itemBelowTerrainIsFlaggedAsCollision_data()
{
    QTest::addColumn<double>("secondHeightAboveTerrain");

    QTest::newRow("oneItemAboveTerrain") << 50.0;
    // Every altitude in the mission is the same: there is no range of altitudes to place the items in
    QTest::newRow("allItemsAtTheSameAltitude") << -5.0;
}

void MissionControllerTest::_itemBelowTerrainIsFlaggedAsCollision()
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

void MissionControllerTest::_testTerrainSplineBelowTerrainCollides()
{
    // Flat terrain, with a terrain-frame spline between two points 5 m above it. The next waypoint is 100 m up, and
    // ArduPilot's curve dips before it climbs towards it: to almost 7 m below the terrain at the middle of the leg.
    // A straight terrain leg keeps its clearance between those of its ends, so only a spline can do this.
    const QGeoCoordinate center = TerrainTest::flat10Region().center();
    const double lowAlt = UnitTestTerrainData::Flat10Region::amslElevation + 5.0;
    const QGeoCoordinate origin(center.latitude(), center.longitude(), lowAlt);
    const QGeoCoordinate toDestination = center.atDistanceAndAzimuth(200, 0);
    const QGeoCoordinate destination(toDestination.latitude(), toDestination.longitude(), lowAlt);
    const QGeoCoordinate toNext = center.atDistanceAndAzimuth(400, 0);
    auto splinePath = [&](double nextAgl) {
        const QList<FlightPathSegment::SplinePoint> points = {
            {.coord = origin, .navTarget = true, .terrainFrame = true, .aglAlt = 5.0},
            {.coord = destination, .spline = true, .flyThrough = true, .navTarget = true, .terrainFrame = true, .aglAlt = 5.0},
            {.coord = QGeoCoordinate(toNext.latitude(), toNext.longitude(), UnitTestTerrainData::Flat10Region::amslElevation + nextAgl),
             .navTarget = true,
             .terrainFrame = true,
             .aglAlt = nextAgl},
        };
        return FlightPathSegment::splineSegmentPath(points, 1);
    };

    FlightPathSegment segment(FlightPathSegment::SegmentTypeTerrainFrame, origin, lowAlt, destination, lowAlt, true /* queryTerrainData */, nullptr);
    segment.setSplinePath(splinePath(100.0));
    QTRY_VERIFY_WITH_TIMEOUT(segment.terrainCollision(), TestTimeout::longMs());

    // With the next waypoint at the same clearance the curve stays level and clears the terrain again
    segment.setSplinePath(splinePath(5.0));
    QTRY_VERIFY_WITH_TIMEOUT(!segment.terrainCollision(), TestTimeout::longMs());

    // A vertical spline has no length to sample terrain along, only its two ends. Arriving in a fast descent to 5 m
    // and then splining straight up to 25 m, the curve overshoots downwards to about 3 m below the terrain first.
    const QGeoCoordinate above(center.latitude(), center.longitude(), lowAlt + 20.0);
    auto verticalSplinePath = [&](double approachAgl) {
        const QList<FlightPathSegment::SplinePoint> points = {
            {.coord = QGeoCoordinate(center.latitude(), center.longitude(), UnitTestTerrainData::Flat10Region::amslElevation + approachAgl),
             .navTarget = true,
             .terrainFrame = true,
             .aglAlt = approachAgl},
            {.coord = origin, .flyThrough = true, .navTarget = true, .terrainFrame = true, .aglAlt = 5.0},
            {.coord = above, .spline = true, .navTarget = true, .terrainFrame = true, .aglAlt = 25.0},
        };
        return FlightPathSegment::splineSegmentPath(points, 2);
    };

    FlightPathSegment verticalSegment(FlightPathSegment::SegmentTypeTerrainFrame, origin, lowAlt, above, lowAlt + 20.0, true /* queryTerrainData */, nullptr);
    verticalSegment.setSplinePath(verticalSplinePath(105.0));
    QCOMPARE(verticalSegment.totalDistance(), 0.0);
    QTRY_VERIFY_WITH_TIMEOUT(verticalSegment.terrainCollision(), TestTimeout::longMs());

    // Arriving level, the climb has no overshoot
    verticalSegment.setSplinePath(verticalSplinePath(5.0));
    QTRY_VERIFY_WITH_TIMEOUT(!verticalSegment.terrainCollision(), TestTimeout::longMs());
}

void MissionControllerTest::_testHomeMoveMarksPlanWithItemsChanged_data()
{
    QTest::addColumn<QString>("content");
    QTest::addColumn<bool>("expectDirty");

    // A plan with only its home position has nothing to save
    QTest::newRow("empty plan") << QString() << false;
    QTest::newRow("mission item") << QStringLiteral("mission") << true;
    // The home position is saved with a plan that has no mission items too
    QTest::newRow("fence only") << QStringLiteral("fence") << true;
    QTest::newRow("breach return point only") << QStringLiteral("return") << true;
    QTest::newRow("rally point only") << QStringLiteral("rally") << true;
}

void MissionControllerTest::_testHomeMoveMarksPlanWithItemsChanged()
{
    QFETCH(QString, content);
    QFETCH(bool, expectDirty);

    _initForFirmwareType(MAV_AUTOPILOT_PX4);
    const QGeoCoordinate home = Coord::zurich();
    _missionController->setHomePosition(home);

    if (content == QStringLiteral("mission")) {
        _missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1);
    } else if (content == QStringLiteral("fence")) {
        _masterController->geoFenceController()->addInclusionPolygon(home.atDistanceAndAzimuth(200, 315), home.atDistanceAndAzimuth(200, 135));
    } else if (content == QStringLiteral("return")) {
        _masterController->geoFenceController()->setBreachReturnPoint(home);
    } else if (content == QStringLiteral("rally")) {
        _masterController->rallyPointController()->addPoint(home.atDistanceAndAzimuth(100, 90));
    }
    QCOMPARE(_masterController->isEmpty(), content.isEmpty());

    // As after a save
    _masterController->missionController()->setDirty(false);
    _masterController->geoFenceController()->setDirty(false);
    _masterController->rallyPointController()->setDirty(false);
    QVERIFY(!_missionController->dirty());

    _missionController->setHomePosition(home.atDistanceAndAzimuth(50, 90));
    QCOMPARE(_missionController->dirty(), expectDirty);
}

void MissionControllerTest::_testSegmentMidpointIsHalfwayAlongTheLeg_data()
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

void MissionControllerTest::_testSegmentMidpointIsHalfwayAlongTheLeg()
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

    const QGeoCoordinate midpoint = segment.midpoint();
    QVERIFY(midpoint.isValid());

    // The midpoint is on the path, with as much of it behind as ahead, at the altitude the path has there
    double lengthBefore = qQNaN();
    double altitudeOnPath = qQNaN();
    double travelled = 0;
    for (int i = 1; i < path.count(); i++) {
        const double legLength = path[i - 1].distanceTo(path[i]);
        const double toMidpoint = path[i - 1].distanceTo(midpoint);
        if (qIsNaN(lengthBefore) && (qAbs(toMidpoint + midpoint.distanceTo(path[i]) - legLength) < 0.01)) {
            lengthBefore = travelled + toMidpoint;
            const double along = (legLength > 0) ? (toMidpoint / legLength) : 0.5;
            altitudeOnPath = path[i - 1].altitude() + ((path[i].altitude() - path[i - 1].altitude()) * along);
        }
        travelled += legLength;
    }
    QVERIFY2(!qIsNaN(lengthBefore), "The midpoint is not on the path");
    QVERIFY2(qAbs(lengthBefore - (travelled / 2)) < 0.1, qPrintable(QString::number(lengthBefore)));
    QVERIFY(qAbs(travelled - segment.totalDistance()) < 0.01);

    if (qIsNaN(originAlt) || qIsNaN(destinationAlt)) {
        QVERIFY(qIsNaN(midpoint.altitude()));
    } else {
        QVERIFY2(qAbs(midpoint.altitude() - altitudeOnPath) < 0.01, qPrintable(QString::number(midpoint.altitude())));
        QVERIFY((midpoint.altitude() > originAlt) && (midpoint.altitude() < destinationAlt));
    }

    if (spline) {
        // The curve leaves the chord between the two ends, so their midpoint is not on it
        QVERIFY(midpoint.distanceTo(origin.atDistanceAndAzimuth(150, 90)) > 5.0);
    }
}

void MissionControllerTest::_testSplineExitIgnoresNextRun()
{
    // origin -> spline, then a separate run starting off to the side (after an incomplete survey): no leg joins the
    // spline to that run, so it must not bend the spline. With no other tangent the spline is a straight line.
    const QGeoCoordinate origin = Coord::zurich();
    const QGeoCoordinate splineCoord = origin.atDistanceAndAzimuth(200, 0);
    const QList<FlightPathSegment::SplinePoint> points = {
        {.coord = origin, .navTarget = true},
        {.coord = splineCoord, .spline = true, .flyThrough = true, .navTarget = true},
        {.coord = splineCoord.atDistanceAndAzimuth(200, 90), .navTarget = true, .runStart = true},
        {.coord = splineCoord.atDistanceAndAzimuth(400, 90), .navTarget = true},
    };

    const QVariantList path = FlightPathSegment::splineSegmentPath(points, 1);
    QVERIFY(path.count() > 2);
    for (const QVariant& sample : path) {
        const QGeoCoordinate coord = sample.value<QGeoCoordinate>();
        const double offAzimuth = qDegreesToRadians(origin.azimuthTo(coord) - origin.azimuthTo(splineCoord));
        QVERIFY(qAbs(origin.distanceTo(coord) * std::sin(offAzimuth)) < 0.1);
    }
}

void MissionControllerTest::_testSplineAfterTakeoffStaysLevel()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) takeoff(1) wp2(2) spline3(3) wp4(4), all legs at the same altitude. A multirotor takeoff
    // specifies no coordinate, so the first leg runs from home to wp2: it must not pull the spline into
    // wp3 upwards, since the vehicle climbs vertically at takeoff and then flies level.
    QVERIFY(_missionController->insertTakeoffItem(home, 1));
    SimpleMissionItem* wp2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(150, 270), 2));
    SimpleMissionItem* spline3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(300, 330), 3));
    SimpleMissionItem* wp4 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(350, 20), 4));
    QVERIFY(wp2);
    QVERIFY(spline3);
    QVERIFY(wp4);
    spline3->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);

    QTRY_VERIFY_WITH_TIMEOUT(wp2->simpleFlightPathSegment() && !wp2->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());

    const double legAlt = wp2->amslExitAlt();
    QCOMPARE(spline3->amslEntryAlt(), legAlt);
    for (const QVariant& point : wp2->simpleFlightPathSegment()->splinePath()) {
        QCOMPARE(point.value<QGeoCoordinate>().altitude(), legAlt);
    }
}

void MissionControllerTest::_testSplineFromHomeStartsAtTakeoffAltitude()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // home(0) takeoff(1) spline2(2): the vehicle climbs vertically to the takeoff altitude, then flies the spline
    // from there up to the waypoint's altitude
    SimpleMissionItem* takeoffItem = qobject_cast<SimpleMissionItem*>(_missionController->insertTakeoffItem(home, 1));
    SimpleMissionItem* spline2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2));
    QVERIFY(takeoffItem);
    QVERIFY(spline2);
    spline2->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    takeoffItem->altitude()->setRawValue(30.0);
    spline2->altitude()->setRawValue(80.0);

    QTRY_VERIFY_WITH_TIMEOUT(settingsItem->simpleFlightPathSegment() && !settingsItem->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    const QVariantList path = settingsItem->simpleFlightPathSegment()->splinePath();
    QVERIFY(spline2->amslEntryAlt() > takeoffItem->amslExitAlt());
    QCOMPARE(path.first().value<QGeoCoordinate>().altitude(), takeoffItem->amslExitAlt());
    QCOMPARE(path.last().value<QGeoCoordinate>().altitude(), spline2->amslEntryAlt());
}

void MissionControllerTest::_testLegFromHomeStartsAtTakeoffAltitude_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("climb");

    QTest::newRow("multirotor") << int(MAV_TYPE_QUADROTOR) << true;
    QTest::newRow("fixed wing") << int(MAV_TYPE_FIXED_WING) << false;
}

void MissionControllerTest::_testLegFromHomeStartsAtTakeoffAltitude()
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

void MissionControllerTest::_testReturnLegStaysLevel_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("level");

    QTest::newRow("multirotor") << int(MAV_TYPE_QUADROTOR) << true;
    QTest::newRow("fixed wing") << int(MAV_TYPE_FIXED_WING) << false;
}

void MissionControllerTest::_testReturnLegStaysLevel()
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

void MissionControllerTest::_testSplineSampleCountGrowsWithLength()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    const QGeoCoordinate home = Coord::zurich();
    settingsItem->setCoordinate(home);

    // A short and a long spline leg: the long one needs more samples to keep its chords close to the curve
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 0), 1));
    SimpleMissionItem* shortSpline = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 2));
    SimpleMissionItem* longSpline = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(10000, 0), 3));
    QVERIFY(wp1);
    QVERIFY(shortSpline);
    QVERIFY(longSpline);
    shortSpline->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    longSpline->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);

    QTRY_VERIFY_WITH_TIMEOUT(shortSpline->simpleFlightPathSegment() && !shortSpline->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    const int shortCount = wp1->simpleFlightPathSegment()->splinePath().count();
    const int longCount = shortSpline->simpleFlightPathSegment()->splinePath().count();
    QVERIFY(shortCount >= 21);
    QVERIFY(longCount > shortCount);
    QVERIFY(longCount >= 10000 / 100);
}

void MissionControllerTest::_testReturnLegIsMeasuredStraight()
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

void MissionControllerTest::_testSplineTerrainProfile()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    MissionSettingsItem* settingsItem = _missionController->visualItems()->value<MissionSettingsItem*>(0);
    QVERIFY(settingsItem);
    // Synthetic terrain: constant 10 m AMSL across the whole region
    const QGeoCoordinate regionCenter = TerrainTest::flat10Region().center();
    const QGeoCoordinate home(regionCenter.latitude(), regionCenter.longitude(), UnitTestTerrainData::Flat10Region::amslElevation);
    settingsItem->setCoordinate(home);

    // home(0) wp1(1) spline2(2) wp3(3): the spline leg doubles back so its curve is much longer than its chord
    SimpleMissionItem* wp1 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0), 1));
    SimpleMissionItem* spline2 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(200, 0).atDistanceAndAzimuth(100, 90), 2));
    SimpleMissionItem* wp3 = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(home.atDistanceAndAzimuth(100, 90), 3));
    QVERIFY(wp1);
    QVERIFY(spline2);
    QVERIFY(wp3);
    spline2->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    wp1->altitude()->setRawValue(40.0);
    spline2->altitude()->setRawValue(80.0);

    QCOMPARE_TRUE_WAIT(_missionController->simpleFlightPathSegments()->count(), 2, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(wp1->simpleFlightPathSegment() && !wp1->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    FlightPathSegment* splineLeg = wp1->simpleFlightPathSegment();

    // The leg's length is the curve's arc length, not the chord
    const double chordLength = wp1->coordinate().distanceTo(spline2->coordinate());
    const QList<double>& sampleDistances = splineLeg->splineSampleDistances();
    QCOMPARE(sampleDistances.count(), splineLeg->splinePath().count());
    QCOMPARE(sampleDistances.first(), 0.0);
    QCOMPARE(splineLeg->totalDistance(), sampleDistances.last());
    QVERIFY(splineLeg->totalDistance() > chordLength + 1.0);

    // The flown altitude follows the samples between the endpoint altitudes
    QCOMPARE(splineLeg->amslAltitudeAtDistance(0.0), splineLeg->coord1AMSLAlt());
    QCOMPARE(splineLeg->amslAltitudeAtDistance(splineLeg->totalDistance()), splineLeg->coord2AMSLAlt());
    const int middleSample = sampleDistances.count() / 2;
    QCOMPARE(splineLeg->amslAltitudeAtDistance(sampleDistances[middleSample]), splineLeg->splinePath()[middleSample].value<QGeoCoordinate>().altitude());

    // Terrain is sampled along the curve: the samples span the arc length at the path query spacing. The segment
    // first samples its chord when created, so wait for the curve's own sample count rather than any result.
    const int heightCount = qCeil(splineLeg->totalDistance() / TerrainElevation::kPathSpacingMeters) + 1;
    QVERIFY(heightCount > qCeil(chordLength / TerrainElevation::kPathSpacingMeters) + 1);
    QTRY_COMPARE_WITH_TIMEOUT(splineLeg->amslTerrainHeights().count(), heightCount, TestTimeout::longMs());
    QVERIFY(qAbs((splineLeg->distanceBetween() * (heightCount - 1)) - splineLeg->totalDistance()) < 1.0);
    for (const QVariant& height : splineLeg->amslTerrainHeights()) {
        QCOMPARE(height.toDouble(), UnitTestTerrainData::Flat10Region::amslElevation);
    }
    QVERIFY(!splineLeg->terrainCollision());

    // The curve is checked along its length, not just between its endpoints: both endpoints sit 5 m above the
    // terrain, but a steep climb demanded by the next waypoint makes the Hermite curve dip through the ground on
    // its way in. The straight chord between the endpoints never does.
    wp1->altitude()->setRawValue(5.0);
    spline2->altitude()->setRawValue(5.0);
    wp3->altitude()->setRawValue(5.0);
    QTRY_COMPARE_WITH_TIMEOUT(splineLeg->splinePath().last().value<QGeoCoordinate>().altitude(), spline2->amslEntryAlt(), TestTimeout::mediumMs());
    QVERIFY(splineLeg->coord1AMSLAlt() > UnitTestTerrainData::Flat10Region::amslElevation);
    QVERIFY(splineLeg->coord2AMSLAlt() > UnitTestTerrainData::Flat10Region::amslElevation);
    wp3->altitude()->setRawValue(100.0);
    QTRY_VERIFY_WITH_TIMEOUT(splineLeg->terrainCollision(), TestTimeout::longMs());
    wp3->altitude()->setRawValue(5.0);
    QTRY_VERIFY_WITH_TIMEOUT(!splineLeg->terrainCollision(), TestTimeout::longMs());

    // A vertical spline (same position, lower altitude) has no horizontal extent but still descends into terrain.
    // The waypoint before it holds, so no velocity is carried into the spline to swing it out horizontally.
    spline2->altitude()->setRawValue(80.0);
    wp3->missionItem().setParam1(5.0);
    SimpleMissionItem* verticalSpline = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(wp3->coordinate(), 4));
    QVERIFY(verticalSpline);
    verticalSpline->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);
    verticalSpline->altitude()->setRawValue(-20.0);
    QTRY_VERIFY_WITH_TIMEOUT(wp3->simpleFlightPathSegment() && !wp3->simpleFlightPathSegment()->splinePath().isEmpty(), TestTimeout::mediumMs());
    FlightPathSegment* verticalLeg = wp3->simpleFlightPathSegment();
    QCOMPARE(verticalLeg->totalDistance(), 0.0);
    QTRY_VERIFY_WITH_TIMEOUT(verticalLeg->terrainCollision(), TestTimeout::longMs());
}

void MissionControllerTest::_testSplitSegmentTracksSegmentRebuild_data()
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

void MissionControllerTest::_testSplitSegmentTracksSegmentRebuild()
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

void MissionControllerTest::_testSplitSegmentWhenCurrentItemGainsCoordinate()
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

void MissionControllerTest::_testSplitSegmentNotOnLegFromHome()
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
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString planPath = QStringLiteral("%1/test.%2").arg(tmpDir.path(), _masterController->fileExtension());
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
    const QList<Fact*> unitsFacts = {
        unitsSettings->horizontalDistanceUnits(),
        unitsSettings->verticalDistanceUnits(),
        unitsSettings->areaUnits(),
        unitsSettings->speedUnits(),
    };
    QVariantList savedUnits;
    for (const Fact* fact : unitsFacts) {
        savedUnits.append(fact->rawValue());
    }
    const auto restoreUnits = qScopeGuard([&unitsFacts, &savedUnits] {
        for (qsizetype i = 0; i < unitsFacts.count(); i++) {
            unitsFacts[i]->setRawValue(savedUnits[i]);
        }
    });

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
    const QVariant savedDefaultAlt = defaultAltFact->rawValue();
    const auto restoreDefaultAlt = qScopeGuard([defaultAltFact, savedDefaultAlt] { defaultAltFact->setRawValue(savedDefaultAlt); });
    defaultAltFact->setRawValue(savedDefaultAlt.toDouble() + 10.0);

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
    const QVariant savedDefaultAlt = defaultAltFact->rawValue();
    const auto restoreDefaultAlt = qScopeGuard([defaultAltFact, savedDefaultAlt] { defaultAltFact->setRawValue(savedDefaultAlt); });

    const double originalAlt = altFact->rawValue().toDouble();
    const double newDefaultAlt = originalAlt + 37.0;
    defaultAltFact->setRawValue(newDefaultAlt);
    _missionController->applyDefaultMissionAltitude();

    QCOMPARE(altFact->rawValue().toDouble(), expectUpdated ? newDefaultAlt : originalAlt);
}

#include "UnitTest.h"

UT_REGISTER_TEST(MissionControllerTest, TestLabel::Integration, TestLabel::MissionManager)
