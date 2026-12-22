#include "MissionControllerHomeTest.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "GeoFenceController.h"
#include "MissionController.h"
#include "MissionSettingsItem.h"
#include "PlanMasterController.h"
#include "QmlObjectListModel.h"
#include "RallyPointController.h"
#include "SimpleMissionItem.h"
#include "TakeoffMissionItem.h"
#include "TestFixtures.h"
#include "UnitTestCoords.h"
#include "Vehicle.h"

using namespace TestFixtures;

namespace {

// Coordinate checks involve geodesic reconstruction
constexpr double kCoordToleranceMeters = 0.5;

}  // namespace

void MissionControllerHomeTest::_testInsertValidityHomePositionGating()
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

void MissionControllerHomeTest::_testHomePositionFromUnderwayVehicleIsNotMovable()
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

void MissionControllerHomeTest::_testPlanLoadKeepsUnderwayVehicleHome_data()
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

void MissionControllerHomeTest::_testPlanLoadKeepsUnderwayVehicleHome()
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

void MissionControllerHomeTest::_testVehicleMissionDownloadKeepsUnderwayVehicleHome()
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

void MissionControllerHomeTest::_testHomeMoveMarksPlanWithItemsChanged_data()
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

void MissionControllerHomeTest::_testHomeMoveMarksPlanWithItemsChanged()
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

UT_REGISTER_TEST(MissionControllerHomeTest, TestLabel::Integration, TestLabel::MissionManager)
