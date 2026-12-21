#include "PlanMasterControllerTest.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "GeoFenceController.h"
#include "GeoFenceManager.h"
#include "MissionController.h"
#include "MissionManager.h"
#include "MockLink.h"
#include "MultiSignalSpy.h"
#include "MultiVehicleManager.h"
#include "PlanCreator.h"
#include "PlanMasterController.h"
#include "QGCCorePlugin.h"
#include "QGCFenceCircle.h"
#include "QGCFencePolygon.h"
#include "QGCMapCircle.h"
#include "QGCMapPolygon.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "RallyPoint.h"
#include "RallyPointController.h"
#include "RallyPointManager.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "StructureScanPlanCreator.h"
#include "SurveyComplexItem.h"
#include "SurveyPlanCreator.h"
#include "TakeoffMissionItem.h"
#include "UnitTestCoords.h"
#include "Vehicle.h"
#include "VisualMissionItem.h"

void PlanMasterControllerTest::init()
{
    UnitTest::init();
    MultiVehicleManager::instance()->init();
    _masterController = new PlanMasterController(this);
    _masterController->setFlyView(false);
    _masterController->start();
}

void PlanMasterControllerTest::cleanup()
{
    delete _masterController;
    _masterController = nullptr;
    _disconnectMockLink();
    UnitTest::cleanup();
}

void PlanMasterControllerTest::_testKeptPlanFollowsCurrentVehicleHome_data()
{
    QTest::addColumn<bool>("initiallyDirty");
    QTest::addColumn<bool>("initialPlanComplete");
    QTest::addColumn<bool>("linkedTakeoff");
    QTest::addColumn<bool>("altitudeOnly");
    QTest::addColumn<QString>("planElement");
    QTest::newRow("clean-pending") << false << false << true << false << QStringLiteral("mission");
    QTest::newRow("clean-loaded") << false << true << true << false << QStringLiteral("mission");
    QTest::newRow("dirty-pending") << true << false << true << false << QStringLiteral("mission");
    QTest::newRow("dirty-loaded") << true << true << true << false << QStringLiteral("mission");
    QTest::newRow("saved-waypoint-pending") << false << false << false << false << QStringLiteral("mission");
    QTest::newRow("saved-waypoint-loaded") << false << true << false << false << QStringLiteral("mission");
    QTest::newRow("saved-waypoint-altitude-only") << false << true << false << true << QStringLiteral("mission");
    QTest::newRow("saved-fence") << false << true << false << false << QStringLiteral("fence");
    QTest::newRow("saved-return-point") << false << true << false << false << QStringLiteral("return");
    QTest::newRow("saved-rally") << false << true << false << false << QStringLiteral("rally");
}

void PlanMasterControllerTest::_testKeptPlanFollowsCurrentVehicleHome()
{
    QFETCH(bool, initiallyDirty);
    QFETCH(bool, initialPlanComplete);
    QFETCH(bool, linkedTakeoff);
    QFETCH(bool, altitudeOnly);
    QFETCH(QString, planElement);

    MissionController* const mission = _masterController->missionController();
    Vehicle* const firstVehicle = _masterController->managerVehicle();
    QGeoCoordinate firstHome(47.3977, 8.5456, 488.0);
    firstVehicle->_setHomePosition(firstHome);
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
    firstVehicle->_setUnderway(true);
    QVERIFY(mission->homePositionFromVehicle());
    QVERIFY(!_masterController->dirtyForSave());
    TakeoffMissionItem* takeoff = nullptr;
    if (linkedTakeoff) {
        takeoff = qobject_cast<TakeoffMissionItem*>(mission->insertTakeoffItem(firstHome, 1));
        QVERIFY(takeoff);
        QVERIFY(takeoff->launchTakeoffAtSameLocation());
    } else if (planElement == QStringLiteral("mission")) {
        QVERIFY(mission->insertSimpleMissionItem(firstHome.atDistanceAndAzimuth(100, 0), 1));
    } else if (planElement == QStringLiteral("fence")) {
        _masterController->geoFenceController()->addInclusionCircle(firstHome.atDistanceAndAzimuth(200, 315), firstHome.atDistanceAndAzimuth(200, 135));
    } else if (planElement == QStringLiteral("return")) {
        _masterController->geoFenceController()->setBreachReturnPoint(firstHome);
    } else {
        _masterController->rallyPointController()->addPoint(firstHome);
    }
    QVERIFY(_masterController->dirtyForSave());
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    if (!initiallyDirty) {
        QVERIFY(_masterController->saveToFile(tempDir.filePath(QStringLiteral("plan.plan"))));
        QVERIFY(!_masterController->dirtyForSave());
    }

    PlanMasterController otherController(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    Vehicle* const secondVehicle = otherController.controllerVehicle();
    QGeoCoordinate secondHome = altitudeOnly ? QGeoCoordinate(firstHome.latitude(), firstHome.longitude(), 500.0) : QGeoCoordinate(48.0, 9.0, 500.0);
    secondVehicle->_setHomePosition(secondHome);
    secondVehicle->_setUnderway(true);
    if (initialPlanComplete) {
        secondVehicle->forceInitialPlanRequestComplete();
    }
    _masterController->_activeVehicleChanged(secondVehicle);
    QCOMPARE(mission->plannedHomePosition(), secondHome);
    QVERIFY(mission->homePositionFromVehicle());
    QVERIFY(!_masterController->isEmpty());
    QVERIFY(_masterController->dirtyForSave());
    if (takeoff) {
        QCOMPARE(takeoff->coordinate().latitude(), secondHome.latitude());
        QCOMPARE(takeoff->coordinate().longitude(), secondHome.longitude());
    }

    firstVehicle->_setUnderway(false);
    QCOMPARE(mission->plannedHomePosition(), secondHome);
    QVERIFY(mission->homePositionFromVehicle());

    if (!initialPlanComplete) {
        secondVehicle->forceInitialPlanRequestComplete();
    }
    QVERIFY(!_masterController->isEmpty());

    QVERIFY(_masterController->saveToFile(tempDir.filePath(QStringLiteral("plan.plan"))));
    QVERIFY(!_masterController->dirtyForSave());
    secondVehicle->_setHomePosition(secondHome);
    QVERIFY(!_masterController->dirtyForSave());
    secondHome.setAltitude(secondHome.altitude() + 10.0);
    secondVehicle->_setHomePosition(secondHome);
    QCOMPARE(mission->plannedHomePosition(), secondHome);
    QVERIFY(_masterController->dirtyForSave());

    _masterController->_activeVehicleChanged(nullptr);
    QVERIFY(!_masterController->isEmpty());
    QVERIFY(!mission->homePositionFromVehicle());
    QCOMPARE(mission->plannedHomePosition(), secondHome);
}

void PlanMasterControllerTest::_testInitialDownloadPreservesEdits_data()
{
    QTest::addColumn<QString>("editTarget");
    QTest::addColumn<bool>("deferredDirty");
    QTest::addColumn<int>("switchAfterEdit");
    QTest::addColumn<bool>("removeEdit");
    QTest::addColumn<bool>("clearPlan");
    QTest::addColumn<bool>("dirtyBeforeConnect");
    QTest::newRow("no edits") << QString() << false << 0 << false << false << false;
    QTest::newRow("dirty empty before connect") << QString() << false << 0 << false << false << true;
    QTest::newRow("clear editor") << QStringLiteral("mission") << false << 0 << false << true << false;
    QTest::newRow("home before connect") << QStringLiteral("home before connect") << false << 0 << false << false << false;
    QTest::newRow("home") << QStringLiteral("home") << false << 0 << false << false << false;
    QTest::newRow("home disconnect") << QStringLiteral("home") << false << 1 << false << false << false;
    QTest::newRow("home vehicle switch") << QStringLiteral("home") << false << 2 << false << false << false;
    QTest::newRow("home clear editor") << QStringLiteral("home") << false << 0 << false << true << false;
    QTest::newRow("home clear editor vehicle switch") << QStringLiteral("home") << false << 2 << false << true << false;
    for (const QString& target : {QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("rally")}) {
        QTest::newRow(qPrintable(target)) << target << false << 0 << false << false << false;
        QTest::newRow(qPrintable(target + QStringLiteral(" removed"))) << target << false << 0 << true << false << false;
        QTest::newRow(qPrintable(target + QStringLiteral(" deferred dirty"))) << target << true << 0 << false << false << false;
        QTest::newRow(qPrintable(target + QStringLiteral(" disconnect"))) << target << false << 1 << false << false << false;
        QTest::newRow(qPrintable(target + QStringLiteral(" vehicle switch"))) << target << true << 2 << false << false << false;
    }
}

void PlanMasterControllerTest::_testInitialDownloadPreservesEdits()
{
    QFETCH(QString, editTarget);
    QFETCH(bool, deferredDirty);
    QFETCH(int, switchAfterEdit);
    QFETCH(bool, removeEdit);
    QFETCH(bool, clearPlan);
    QFETCH(bool, dirtyBeforeConnect);

    MissionController* const mission = _masterController->missionController();
    GeoFenceController* const fence = _masterController->geoFenceController();
    RallyPointController* const rally = _masterController->rallyPointController();
    const QGeoCoordinate center(47.3977, 8.5456);
    if (editTarget == QStringLiteral("home before connect")) {
        mission->setHomePosition(center);
    }
    if (dirtyBeforeConnect) {
        QVERIFY(mission->insertSimpleMissionItem(center, 1, false));
        mission->removeVisualItem(1);
        QVERIFY(_masterController->isEmpty());
        QVERIFY(_masterController->dirtyForSave());
    }
    PlanMasterController otherController(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    Vehicle* const vehicle = otherController.controllerVehicle();
    const auto disconnectVehicle = qScopeGuard([this] { _masterController->_activeVehicleChanged(nullptr); });
    _masterController->_activeVehicleChanged(vehicle);
    QCOMPARE(_masterController->initialPlanLoadPending(), !dirtyBeforeConnect && editTarget != QStringLiteral("home before connect"));

    QSignalSpy missionLoadSpy(mission, &MissionController::newItemsFromVehicle);
    QSignalSpy fenceLoadSpy(fence, &GeoFenceController::loadComplete);
    QSignalSpy rallyLoadSpy(rally, &RallyPointController::loadComplete);
    emit vehicle->missionManager()->newMissionItemsAvailable(false);
    emit vehicle->geoFenceManager()->loadComplete();
    QCOMPARE(missionLoadSpy.count(), 0);
    QCOMPARE(fenceLoadSpy.count(), 0);
    QCOMPARE(rallyLoadSpy.count(), 0);

    if (dirtyBeforeConnect) {
        emit vehicle->rallyPointManager()->loadComplete();
        QCOMPARE(missionLoadSpy.count(), 0);
        QCOMPARE(fenceLoadSpy.count(), 0);
        QCOMPARE(rallyLoadSpy.count(), 0);
        QVERIFY(_masterController->isEmpty());
        QVERIFY(_masterController->dirtyForSave());
        _masterController->_activeVehicleChanged(nullptr);
        return;
    }

    if (editTarget == QStringLiteral("mission")) {
        QVERIFY(mission->insertSimpleMissionItem(center, 1, false));
    } else if (editTarget == QStringLiteral("fence")) {
        fence->addInclusionCircle(center.atDistanceAndAzimuth(300, 315), center.atDistanceAndAzimuth(300, 135));
    } else if (editTarget == QStringLiteral("rally")) {
        rally->addPoint(center);
    } else if (editTarget == QStringLiteral("home")) {
        mission->setHomePosition(center);
        QCOMPARE(mission->plannedHomePosition(), center);
        QVERIFY(!_masterController->dirtyForSave());
    }
    if (removeEdit) {
        if (editTarget == QStringLiteral("mission")) {
            mission->removeVisualItem(1);
        } else if (editTarget == QStringLiteral("fence")) {
            fence->deleteCircle(0);
        } else {
            rally->removePoint(rally->points()->get(0));
        }
        QVERIFY(_masterController->isEmpty());
    }
    if (clearPlan) {
        _masterController->removeAll();
        QVERIFY(_masterController->isEmpty());
        QVERIFY(!_masterController->dirtyForSave());
    }
    if (deferredDirty) {
        _masterController->_setDirtyForSaveUnitTest(false);
    }

    if (switchAfterEdit) {
        PlanMasterController thirdController(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
        const auto disconnectThird = qScopeGuard([this] { _masterController->_activeVehicleChanged(nullptr); });
        _masterController->_activeVehicleChanged(switchAfterEdit == 1 ? nullptr : thirdController.controllerVehicle());
        if (editTarget == QStringLiteral("home")) {
            QVERIFY(!_masterController->dirtyForSave());
            QVERIFY(!_masterController->containsItems());
            if (!clearPlan) {
                QCOMPARE(mission->plannedHomePosition(), center);
            }
            if (switchAfterEdit == 2) {
                thirdController.controllerVehicle()->forceInitialPlanRequestComplete();
                if (!clearPlan) {
                    QCOMPARE(mission->plannedHomePosition(), center);
                }
                QCOMPARE(missionLoadSpy.count(), clearPlan ? 1 : 0);
            }
        } else {
            QVERIFY(_masterController->dirtyForSave());
            QVERIFY(_masterController->containsItems());
        }
        _masterController->_activeVehicleChanged(nullptr);
        return;
    }

    emit vehicle->rallyPointManager()->loadComplete();

    if (editTarget.isEmpty()) {
        QVERIFY(!_masterController->dirtyForSave());
        QCOMPARE(missionLoadSpy.count(), 1);
        QCOMPARE(fenceLoadSpy.count(), 1);
        QCOMPARE(rallyLoadSpy.count(), 1);
    } else {
        QCOMPARE(_masterController->dirtyForSave(), !clearPlan && editTarget != QStringLiteral("home") && editTarget != QStringLiteral("home before connect"));
        QCOMPARE(missionLoadSpy.count(), 0);
        QCOMPARE(fenceLoadSpy.count(), 0);
        QCOMPARE(rallyLoadSpy.count(), 0);
        QCOMPARE(mission->containsItems(), !removeEdit && !clearPlan && editTarget == QStringLiteral("mission"));
        QCOMPARE(fence->containsItems(), !removeEdit && !clearPlan && editTarget == QStringLiteral("fence"));
        QCOMPARE(rally->containsItems(), !removeEdit && !clearPlan && editTarget == QStringLiteral("rally"));
        if ((editTarget == QStringLiteral("home") || editTarget == QStringLiteral("home before connect")) && !clearPlan) {
            QCOMPARE(mission->plannedHomePosition(), center);
        }
    }

    _masterController->_activeVehicleChanged(nullptr);
}

void PlanMasterControllerTest::_testKeptPlanRemainsUnchangedAfterSave_data()
{
    QTest::addColumn<QString>("planElement");
    QTest::addColumn<QString>("action");
    for (const QString& element : {QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("return point"), QStringLiteral("rally")}) {
        for (const QString& action : {QStringLiteral("vehicle switch"), QStringLiteral("clean vehicle switch"), QStringLiteral("different vehicle type"),
                                      QStringLiteral("pending download"), QStringLiteral("open before completion"), QStringLiteral("save before completion")}) {
            QTest::newRow(qPrintable(element + QLatin1Char(' ') + action)) << element << action;
        }
    }
    QTest::newRow("fence after mission removal different vehicle type") << QStringLiteral("fence after mission removal") << QStringLiteral("different vehicle type");
}

void PlanMasterControllerTest::_testKeptPlanRemainsUnchangedAfterSave()
{
    QFETCH(QString, planElement);
    QFETCH(QString, action);

    MissionController* const mission = _masterController->missionController();
    GeoFenceController* const fence = _masterController->geoFenceController();
    RallyPointController* const rally = _masterController->rallyPointController();
    const QGeoCoordinate coordinate(47.3977, 8.5456);
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString planFile = tempDir.filePath(QStringLiteral("kept.plan"));
    const auto addItem = [&]() {
        if (planElement == QStringLiteral("mission")) {
            mission->insertSimpleMissionItem(coordinate, 1, false);
        } else if (planElement == QStringLiteral("fence") || planElement == QStringLiteral("fence after mission removal")) {
            fence->addInclusionCircle(coordinate.atDistanceAndAzimuth(300, 315), coordinate.atDistanceAndAzimuth(300, 135));
            if (planElement == QStringLiteral("fence after mission removal")) {
                mission->insertSimpleMissionItem(coordinate, 1, false);
                mission->removeVisualItem(1);
            }
        } else if (planElement == QStringLiteral("return point")) {
            fence->setBreachReturnPoint(coordinate);
        } else {
            rally->addPoint(coordinate);
        }
    };
    const bool differentVehicleType = action == QStringLiteral("different vehicle type");
    if (action == QStringLiteral("vehicle switch") || action == QStringLiteral("clean vehicle switch") || differentVehicleType ||
        action == QStringLiteral("open before completion")) {
        addItem();
    }
    if (action == QStringLiteral("clean vehicle switch") || differentVehicleType) {
        QVERIFY(_masterController->saveToFile(planFile));
    }
    if (action == QStringLiteral("open before completion")) {
        QVERIFY(_masterController->saveToFile(planFile));
        _masterController->removeAll();
    }

    const MAV_AUTOPILOT originalFirmware = _masterController->controllerVehicle()->firmwareType();
    const MAV_TYPE originalType = _masterController->controllerVehicle()->vehicleType();
    const bool openDifferentType = action == QStringLiteral("open before completion");
    const MAV_AUTOPILOT otherFirmware = (differentVehicleType || openDifferentType) && originalFirmware == MAV_AUTOPILOT_PX4 ? MAV_AUTOPILOT_ARDUPILOTMEGA : MAV_AUTOPILOT_PX4;
    const MAV_TYPE otherType = (differentVehicleType || openDifferentType) && originalType != MAV_TYPE_FIXED_WING ? MAV_TYPE_FIXED_WING : MAV_TYPE_QUADROTOR;
    PlanMasterController otherController(otherFirmware, otherType);
    Vehicle* const vehicle = otherController.controllerVehicle();
    const auto disconnectVehicle = qScopeGuard([this] { _masterController->_activeVehicleChanged(nullptr); });
    if (differentVehicleType) {
        AppSettings* const settings = SettingsManager::instance()->appSettings();
        settings->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(otherFirmware));
        settings->offlineEditingVehicleClass()->setRawValue(QGCMAVLink::vehicleClass(otherType));
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), originalFirmware);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), originalType);
    }
    _masterController->_activeVehicleChanged(vehicle);
    if (differentVehicleType) {
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), originalFirmware);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), originalType);
    }
    if (action == QStringLiteral("pending download") || action == QStringLiteral("save before completion")) {
        addItem();
    } else if (action == QStringLiteral("open before completion")) {
        _masterController->loadFromFile(planFile);
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), originalFirmware);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), originalType);
    }
    if (action == QStringLiteral("pending download")) {
        vehicle->forceInitialPlanRequestComplete();
    }
    if (action != QStringLiteral("open before completion") && action != QStringLiteral("clean vehicle switch") && !differentVehicleType) {
        QVERIFY(_masterController->dirtyForSave());
        QVERIFY(_masterController->saveToFile(planFile));
    }
    QVERIFY(!_masterController->dirtyForSave());

    QSignalSpy missionLoadSpy(mission, &MissionController::newItemsFromVehicle);
    QSignalSpy fenceLoadSpy(fence, &GeoFenceController::loadComplete);
    QSignalSpy rallyLoadSpy(rally, &RallyPointController::loadComplete);
    emit vehicle->missionManager()->newMissionItemsAvailable(false);
    emit vehicle->geoFenceManager()->loadComplete();
    emit vehicle->rallyPointManager()->loadComplete();
    emit vehicle->missionManager()->removeAllComplete(false);
    emit vehicle->geoFenceManager()->removeAllComplete(false);
    emit vehicle->rallyPointManager()->removeAllComplete(false);
    if (!vehicle->initialPlanRequestComplete()) {
        vehicle->forceInitialPlanRequestComplete();
    }
    QCOMPARE(missionLoadSpy.count(), 0);
    QCOMPARE(fenceLoadSpy.count(), 0);
    QCOMPARE(rallyLoadSpy.count(), 0);
    QCOMPARE(mission->containsItems(), planElement == QStringLiteral("mission"));
    QCOMPARE(fence->containsItems(), planElement == QStringLiteral("fence") || planElement == QStringLiteral("fence after mission removal"));
    QCOMPARE(rally->containsItems(), planElement == QStringLiteral("rally"));
    QCOMPARE(fence->breachReturnPoint().isValid(), planElement == QStringLiteral("return point"));
    QCOMPARE(_masterController->currentPlanFile(), planFile);
    QVERIFY(!_masterController->dirtyForSave());

    _masterController->_showPlanFromManagerVehicle();
    if (differentVehicleType) {
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), otherFirmware);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), otherType);
    }
    QVERIFY(!missionLoadSpy.isEmpty());
    QVERIFY(!fenceLoadSpy.isEmpty());
    QVERIFY(!rallyLoadSpy.isEmpty());
    QVERIFY(!_masterController->containsItems());
    QVERIFY(!fence->breachReturnPoint().isValid());
    if (differentVehicleType) {
        AppSettings* const settings = SettingsManager::instance()->appSettings();
        settings->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(originalFirmware));
        settings->offlineEditingVehicleClass()->setRawValue(QGCMAVLink::vehicleClass(originalType));
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), originalFirmware);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), originalType);
    }

    _masterController->_activeVehicleChanged(nullptr);
}

void PlanMasterControllerTest::_testMissionPlannerFileLoad()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QCOMPARE(_masterController->missionController()->visualItems()->count(), 6);
}

void PlanMasterControllerTest::_testManualTestPlansLoad_data()
{
    QTest::addColumn<QString>("planPath");

    const QDir plansDir(QStringLiteral(":/unittest/manualTestPlans"));
    const QStringList planFiles = plansDir.entryList({QStringLiteral("*.plan")}, QDir::Files);
    QVERIFY(!planFiles.isEmpty());
    for (const QString& planFile : planFiles) {
        QTest::newRow(qPrintable(planFile)) << plansDir.filePath(planFile);
    }
}

// test/plans are hand-loaded for manual testing, so they must stay loadable
void PlanMasterControllerTest::_testManualTestPlansLoad()
{
    QFETCH(QString, planPath);

    _masterController->loadFromFile(planPath);

    QCOMPARE(_masterController->currentPlanFile(), planPath);
    QVERIFY(_masterController->missionController()->visualItems()->count() > 1);
}

void PlanMasterControllerTest::_testTakeoffTextFileLoad_data()
{
    QTest::addColumn<int>("firmwareClass");
    QTest::addColumn<int>("vehicleClass");
    QTest::addColumn<int>("takeoffCommand");

    QTest::newRow("ArduPilot takeoff") << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGCMAVLink::VehicleClassMultiRotor) << int(MAV_CMD_NAV_TAKEOFF);
    QTest::newRow("PX4 VTOL multicopter takeoff") << int(QGCMAVLink::FirmwareClassPX4) << int(QGCMAVLink::VehicleClassVTOL) << int(MAV_CMD_NAV_TAKEOFF);
    QTest::newRow("PX4 VTOL takeoff") << int(QGCMAVLink::FirmwareClassPX4) << int(QGCMAVLink::VehicleClassVTOL) << int(MAV_CMD_NAV_VTOL_TAKEOFF);
}

void PlanMasterControllerTest::_testTakeoffTextFileLoad()
{
    QFETCH(int, firmwareClass);
    QFETCH(int, vehicleClass);
    QFETCH(int, takeoffCommand);

    // Plain-text mission file with home position, takeoff and one waypoint (#13167)
    const QByteArray takeoffMission = QByteArray(
                                          "QGC WPL 110\r\n"
                                          "0\t1\t0\t16\t0\t0\t0\t0\t34.577822\t-112.469101\t584.380005\t1\r\n"
                                          "1\t0\t3\t") +
        QByteArray::number(takeoffCommand) +
        QByteArray("\t20.000000\t0.000000\t0.000000\t0.000000\t0.000000\t0.000000\t30.000000\t1\r\n"
                   "2\t0\t3\t16\t0.000000\t0.000000\t0.000000\t0.000000\t34.469587\t-112.534801\t90.000000\t1\r\n");

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filename = tempDir.filePath(QStringLiteral("TakeoffMission.waypoints"));
    QFile file(filename);
    // No QIODevice::Text: write the CRLF line endings verbatim on all platforms to match
    // the original repro file from the issue.
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(takeoffMission) != -1);
    file.close();

    SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass()->setRawValue(firmwareClass);
    SettingsManager::instance()->appSettings()->offlineEditingVehicleClass()->setRawValue(vehicleClass);

    _masterController->loadFromFile(filename);

    QmlObjectListModel* visualItems = _masterController->missionController()->visualItems();
    QCOMPARE(visualItems->count(), 3);  // Mission settings, takeoff, waypoint

    // The original bug caused the takeoff item to consume the following waypoint line,
    // resulting in a single takeoff item carrying the waypoint's values.
    TakeoffMissionItem* takeoffItem = visualItems->value<TakeoffMissionItem*>(1);
    QVERIFY(takeoffItem);
    QCOMPARE(static_cast<MAV_CMD>(takeoffItem->command()), static_cast<MAV_CMD>(takeoffCommand));
    QCOMPARE(takeoffItem->missionItem().param7(), 30.0);

    SimpleMissionItem* waypointItem = visualItems->value<SimpleMissionItem*>(2);
    QVERIFY(waypointItem);
    QVERIFY(!waypointItem->isTakeoffItem());
    QCOMPARE(static_cast<MAV_CMD>(waypointItem->command()), MAV_CMD_NAV_WAYPOINT);
    QCOMPARE(waypointItem->missionItem().param7(), 90.0);
}

void PlanMasterControllerTest::_testActiveVehicleChanged()
{
    // The test emits missionManager->error() twice to verify signal propagation.
    // Each emission triggers a showAppMessage debug log via PlanMasterController and a Vehicle warning.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("Mission transfer failed"));
    ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("Mission transfer failed"));
    // There was a defect where the PlanMasterController would, upon a new active vehicle,
    // overzelously disconnect all subscribers interested in the outgoing active vechicle.
    Vehicle* outgoingManagerVehicle = _masterController->managerVehicle();
    // spyMissionManager emulates a subscriber that should not be disconnected when
    // the active vehicle changes
    MultiSignalSpy spyMissionManager;
    spyMissionManager.init(outgoingManagerVehicle->missionManager());
    MultiSignalSpy spyMasterController;
    spyMasterController.init(_masterController);
    // Since MissionManager works with actual vehicles (which we don't have in the test cycle)
    // we have to be a bit creative emulating a signal emitted by a MissionManager.
    emit outgoingManagerVehicle->missionManager()->error(0, "");
    QVERIFY(spyMissionManager.onlyEmittedOnce("error"));
    spyMissionManager.clearSignal("error");
    QVERIFY(spyMissionManager.noneEmitted());

    _connectMockLink(MAV_AUTOPILOT_PX4);
    QVERIFY(spyMasterController.emittedOnce("managerVehicleChanged"));

    emit outgoingManagerVehicle->missionManager()->error(0, "");
    // This signal was affected by the defect - it wouldn't reach the subscriber. Here
    // we make sure it does.
    QVERIFY(spyMissionManager.onlyEmittedOnce("error"));
}

void PlanMasterControllerTest::_testEmptyPlanLoadsVehicleOnce_data()
{
    QTest::addColumn<bool>("transferInProgress");
    QTest::addColumn<bool>("editDuringTransfer");
    QTest::newRow("idle") << false << false;
    QTest::newRow("vehicle transfer in progress") << true << false;
    QTest::newRow("edit during vehicle transfer") << true << true;
}

void PlanMasterControllerTest::_testEmptyPlanLoadsVehicleOnce()
{
    QFETCH(bool, transferInProgress);
    QFETCH(bool, editDuringTransfer);
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->initialPlanRequestComplete(), 10000);

    RallyPointManager* const manager = _vehicle->rallyPointManager();
    const QGeoCoordinate coordinate(47.1, 8.1, 10);
    QSignalSpy sendSpy(manager, &RallyPointManager::sendComplete);
    QSignalSpy loadSpy(manager, &RallyPointManager::loadComplete);
    manager->sendToVehicle({{coordinate, MAV_FRAME_GLOBAL_RELATIVE_ALT}});
    QTRY_COMPARE_WITH_TIMEOUT(sendSpy.count(), 1, 10000);
    QVERIFY(!sendSpy.first().at(0).toBool());
    manager->loadFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(loadSpy.count(), 1, 10000);
    QVERIFY(_masterController->isEmpty());

    if (transferInProgress) {
        manager->loadFromVehicle();
        QVERIFY(manager->inProgress());
    }
    _masterController->_activeVehicleChanged(nullptr);
    _masterController->_activeVehicleChanged(_vehicle);
    RallyPointController* const rally = _masterController->rallyPointController();
    if (editDuringTransfer) {
        rally->addPoint(QGeoCoordinate(47.2, 8.2));
        QTRY_VERIFY_WITH_TIMEOUT(!_masterController->initialPlanLoadPending(), 10000);
        QCOMPARE(rally->points()->count(), 1);
        QCOMPARE(rally->points()->value<RallyPoint*>(0)->coordinate().latitude(), 47.2);
        QVERIFY(_masterController->dirtyForSave());
    } else {
        QTRY_COMPARE_WITH_TIMEOUT(rally->points()->count(), 1, 10000);
        QCOMPARE(rally->points()->value<RallyPoint*>(0)->coordinate(), coordinate);
        QVERIFY(!_masterController->dirtyForSave());

        rally->addPoint(QGeoCoordinate(47.2, 8.2));
        QCOMPARE(rally->points()->count(), 2);
    }
    _masterController->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), 10000);
    QCOMPARE(rally->points()->count(), 1);
    QCOMPARE(rally->points()->value<RallyPoint*>(0)->coordinate(), coordinate);
}

void PlanMasterControllerTest::_initialVehicleMissionRespectsEditor_data()
{
    QTest::addColumn<bool>("editorHasPlan");
    QTest::newRow("empty editor") << false;
    QTest::newRow("edited plan") << true;
}

void PlanMasterControllerTest::_initialVehicleMissionRespectsEditor()
{
    QFETCH(bool, editorHasPlan);
    MissionController* const mission = _masterController->missionController();
    const QGeoCoordinate editorPoint(47.5, 8.6);
    if (editorHasPlan) {
        QVERIFY(mission->insertSimpleMissionItem(editorPoint, 1, false));
    }

    auto* const vehicles = MultiVehicleManager::instance();
    const QPointer<MockLink> link = MockLink::startPX4MockLinkWithMission();
    QVERIFY(link);
    const auto vehicleId = link->vehicleId();
    const auto disconnectLink = qScopeGuard([link, vehicleId, vehicles] {
        if (link) {
            link->disconnect();
        }
        (void) QTest::qWaitFor([vehicles, vehicleId] { return !vehicles->getVehicleById(vehicleId); }, TestTimeout::mediumMs());
    });
    QTRY_VERIFY_WITH_TIMEOUT(vehicles->getVehicleById(vehicleId), TestTimeout::longMs());
    Vehicle* const vehicle = vehicles->getVehicleById(vehicleId);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->initialPlanRequestComplete(), TestTimeout::longMs());
    QTRY_COMPARE_WITH_TIMEOUT(_masterController->managerVehicle(), vehicle, TestTimeout::longMs());
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->initialPlanLoadPending(), TestTimeout::longMs());
    QVERIFY(vehicle->missionManager()->missionItems().count() > 0);

    if (editorHasPlan) {
        QCOMPARE(mission->visualItems()->count(), 2);
        QVERIFY_COORDS_NEAR(mission->visualItems()->value<VisualMissionItem*>(1)->coordinate(), editorPoint, 1.0);
        QVERIFY(_masterController->dirtyForSave());
    } else {
        QVERIFY(mission->visualItems()->count() > 1);
        QVERIFY(!_masterController->dirtyForSave());
        const MAV_AUTOPILOT originalFirmware = _masterController->controllerVehicle()->firmwareType();
        const MAV_TYPE originalType = _masterController->controllerVehicle()->vehicleType();
        PlanMasterController otherController(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_FIXED_WING);
        const auto restoreVehicle = qScopeGuard([this, vehicle] { _masterController->_activeVehicleChanged(vehicle); });
        _masterController->_activeVehicleChanged(otherController.controllerVehicle());
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), originalFirmware);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), originalType);
        _masterController->_activeVehicleChanged(vehicle);
    }
    const int count = mission->visualItems()->count();
    link->disconnect();
    QTRY_VERIFY_WITH_TIMEOUT(_masterController->offline(), TestTimeout::longMs());
    QCOMPARE(mission->visualItems()->count(), count);
}

void PlanMasterControllerTest::_vehicleSwitchKeepsPlanUntilDownload_data()
{
    QTest::addColumn<bool>("differentVehicleType");
    QTest::newRow("same vehicle type") << false;
    QTest::newRow("different vehicle type") << true;
}

void PlanMasterControllerTest::_vehicleSwitchKeepsPlanUntilDownload()
{
    QFETCH(bool, differentVehicleType);
    _connectMockLink(MAV_AUTOPILOT_PX4);
    auto* const vehicles = MultiVehicleManager::instance();
    Vehicle* const firstVehicle = _vehicle;
    expectAppMessage(QRegularExpression(QStringLiteral("Connected to Vehicle [0-9]+")));
    const QPointer<MockLink> secondLink = differentVehicleType ? MockLink::startAPMArduPlaneMockLink() : MockLink::startPX4MockLink();
    QVERIFY(secondLink);
    const auto secondId = secondLink->vehicleId();
    const auto disconnectSecond = qScopeGuard([secondLink, secondId, vehicles] {
        if (secondLink) {
            secondLink->disconnect();
        }
        (void) QTest::qWaitFor([vehicles, secondId] { return !vehicles->getVehicleById(secondId); }, TestTimeout::mediumMs());
    });
    QTRY_VERIFY_WITH_TIMEOUT(vehicles->getVehicleById(secondId), TestTimeout::longMs());
    verifyExpectedLogMessage();
    Vehicle* const secondVehicle = vehicles->getVehicleById(secondId);
    QVERIFY(secondVehicle && secondVehicle != firstVehicle);
    QTRY_VERIFY_WITH_TIMEOUT(secondVehicle->initialPlanRequestComplete(), TestTimeout::longMs());
    vehicles->setActiveVehicle(secondVehicle);
    QTRY_COMPARE_WITH_TIMEOUT(_masterController->managerVehicle(), secondVehicle, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());

    MissionController* const mission = _masterController->missionController();
    GeoFenceController* const fence = _masterController->geoFenceController();
    RallyPointController* const rally = _masterController->rallyPointController();
    const QGeoCoordinate vehiclePoint(47.3977, 8.5456, 50.0);
    mission->setHomePosition(vehiclePoint);
    QVERIFY(mission->insertSimpleMissionItem(vehiclePoint, 1, false));
    fence->addInclusionCircle(vehiclePoint.atDistanceAndAzimuth(100, 315), vehiclePoint.atDistanceAndAzimuth(100, 135));
    fence->circles()->value<QGCFenceCircle*>(0)->radius()->setRawValue(100.0);
    rally->addPoint(vehiclePoint);
    _masterController->sendToVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());
    QVERIFY(!_masterController->dirtyForUpload());

    _masterController->removeAll();
    const QGeoCoordinate editorPoint(47.5, 8.6, 80.0);
    mission->setHomePosition(editorPoint);
    QVERIFY(mission->insertSimpleMissionItem(editorPoint, 1, false));
    fence->addInclusionCircle(editorPoint.atDistanceAndAzimuth(200, 315), editorPoint.atDistanceAndAzimuth(200, 135));
    fence->circles()->value<QGCFenceCircle*>(0)->radius()->setRawValue(200.0);
    rally->addPoint(editorPoint);
    QVERIFY(_masterController->dirtyForSave());

    for (Vehicle* target : {firstVehicle, secondVehicle}) {
        vehicles->setActiveVehicle(target);
        QTRY_COMPARE_WITH_TIMEOUT(_masterController->managerVehicle(), target, TestTimeout::mediumMs());
        QCOMPARE(mission->visualItems()->count(), 2);
        QVERIFY_COORDS_NEAR(mission->visualItems()->value<VisualMissionItem*>(1)->coordinate(), editorPoint, 1.0);
        QCOMPARE(fence->circles()->count(), 1);
        QVERIFY(qAbs(fence->circles()->value<QGCFenceCircle*>(0)->radius()->rawValue().toDouble() - 200.0) < 1.0);
        QCOMPARE(rally->points()->count(), 1);
        QVERIFY_COORDS_NEAR(rally->points()->value<RallyPoint*>(0)->coordinate(), editorPoint, 1.0);
        QVERIFY(_masterController->dirtyForSave());
    }

    _masterController->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());
    QCOMPARE(mission->visualItems()->count(), 2);
    QVERIFY_COORDS_NEAR(mission->visualItems()->value<VisualMissionItem*>(1)->coordinate(), vehiclePoint, 1.0);
    QCOMPARE(fence->circles()->count(), 1);
    QVERIFY(qAbs(fence->circles()->value<QGCFenceCircle*>(0)->radius()->rawValue().toDouble() - 100.0) < 1.0);
    QCOMPARE(rally->points()->count(), 1);
    QVERIFY_COORDS_NEAR(rally->points()->value<RallyPoint*>(0)->coordinate(), vehiclePoint, 1.0);
    QVERIFY(!_masterController->dirtyForSave());

    secondLink->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(_masterController->managerVehicle(), firstVehicle, TestTimeout::longMs());
    QVERIFY_COORDS_NEAR(mission->visualItems()->value<VisualMissionItem*>(1)->coordinate(), vehiclePoint, 1.0);
    QCOMPARE(fence->circles()->count(), 1);
    QCOMPARE(rally->points()->count(), 1);
    if (differentVehicleType) {
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), MAV_AUTOPILOT_ARDUPILOTMEGA);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), MAV_TYPE_FIXED_WING);
        _masterController->loadFromVehicle();
        QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());
        QCOMPARE(_masterController->controllerVehicle()->firmwareType(), MAV_AUTOPILOT_PX4);
        QCOMPARE(_masterController->controllerVehicle()->vehicleType(), MAV_TYPE_QUADROTOR);
        QVERIFY(_masterController->isEmpty());
    }
}

void PlanMasterControllerTest::_flyViewClearKeepsPlanView()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->initialPlanRequestComplete(), TestTimeout::longMs());
    PlanMasterController flyController;
    flyController.setFlyView(true);
    flyController.start();

    MissionController* const mission = _masterController->missionController();
    GeoFenceController* const fence = _masterController->geoFenceController();
    RallyPointController* const rally = _masterController->rallyPointController();
    const QGeoCoordinate point(47.3977, 8.5456, 50.0);
    mission->setHomePosition(point);
    QVERIFY(mission->insertSimpleMissionItem(point, 1, false));
    fence->addInclusionCircle(point.atDistanceAndAzimuth(100, 315), point.atDistanceAndAzimuth(100, 135));
    rally->addPoint(point);
    _masterController->sendToVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());
    QVERIFY(!_masterController->dirtyForUpload());
    QTRY_VERIFY_WITH_TIMEOUT(
        flyController.missionController()->containsItems() && flyController.geoFenceController()->containsItems() && flyController.rallyPointController()->containsItems(),
        TestTimeout::longMs());

    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression(QStringLiteral("Mission transfer failed")));
    ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression(QStringLiteral("Mission transfer failed")));
    _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailReadRequest0ErrorAck, MAV_MISSION_ERROR);
    QSignalSpy missionError(_vehicle->missionManager(), &MissionManager::error);
    flyController.missionController()->loadFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(missionError.count(), 1, TestTimeout::longMs());
    QTRY_VERIFY_WITH_TIMEOUT(!_vehicle->missionManager()->inProgress(), TestTimeout::longMs());
    QCOMPARE(mission->visualItems()->count(), 2);
    QVERIFY_COORDS_NEAR(mission->visualItems()->value<VisualMissionItem*>(1)->coordinate(), point, 1.0);
    QCOMPARE(fence->circles()->count(), 1);
    QCOMPARE(rally->points()->count(), 1);
    QVERIFY(_masterController->dirtyForSave());

    _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailNone, MAV_MISSION_ACCEPTED);
    flyController.missionController()->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!flyController.missionController()->syncInProgress() && flyController.missionController()->containsItems(), TestTimeout::longMs());

    QSignalSpy missionClear(_vehicle->missionManager(), &MissionManager::removeAllComplete);
    flyController.missionController()->removeAllFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(missionClear.count(), 1, TestTimeout::longMs());
    QVERIFY(!missionClear.first().at(0).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!flyController.missionController()->containsItems(), TestTimeout::longMs());
    QVERIFY(_masterController->dirtyForUpload());
    _masterController->_setDirtyForUploadUnitTest(false);

    QSignalSpy fenceClear(_vehicle->geoFenceManager(), &GeoFenceManager::removeAllComplete);
    flyController.geoFenceController()->removeAllFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(fenceClear.count(), 1, TestTimeout::longMs());
    QVERIFY(!fenceClear.first().at(0).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!flyController.geoFenceController()->containsItems(), TestTimeout::longMs());
    QVERIFY(_masterController->dirtyForUpload());
    _masterController->_setDirtyForUploadUnitTest(false);

    QSignalSpy rallyClear(_vehicle->rallyPointManager(), &RallyPointManager::removeAllComplete);
    flyController.rallyPointController()->removeAllFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(rallyClear.count(), 1, TestTimeout::longMs());
    QVERIFY(!rallyClear.first().at(0).toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!flyController.rallyPointController()->containsItems(), TestTimeout::longMs());
    QVERIFY(_masterController->dirtyForUpload());

    QCOMPARE(mission->visualItems()->count(), 2);
    QVERIFY_COORDS_NEAR(mission->visualItems()->value<VisualMissionItem*>(1)->coordinate(), point, 1.0);
    QCOMPARE(fence->circles()->count(), 1);
    QCOMPARE(rally->points()->count(), 1);
    QVERIFY_COORDS_NEAR(rally->points()->value<RallyPoint*>(0)->coordinate(), point, 1.0);
    QVERIFY(_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testEditsDuringBackgroundTransferAreDirty_data()
{
    QTest::addColumn<QString>("transfer");
    QTest::newRow("background download") << QStringLiteral("background");
    QTest::newRow("upload without edits") << QStringLiteral("upload");
    QTest::newRow("upload unsaved plan") << QStringLiteral("upload unsaved");
    QTest::newRow("home changes during upload") << QStringLiteral("upload home");
    QTest::newRow("home altitude changes during upload") << QStringLiteral("upload home altitude");
    QTest::newRow("save home change during upload") << QStringLiteral("upload home saved");
    QTest::newRow("home change during failed upload") << QStringLiteral("upload home error");
    QTest::newRow("failed upload without edits") << QStringLiteral("upload error");
    QTest::newRow("explicit download without edits") << QStringLiteral("download");
    QTest::newRow("home changes during explicit download") << QStringLiteral("download home");
    QTest::newRow("home changes after empty mission download") << QStringLiteral("download home empty mission");
    QTest::newRow("fence changes during explicit download") << QStringLiteral("download fence");
}

void PlanMasterControllerTest::_testEditsDuringBackgroundTransferAreDirty()
{
    QFETCH(QString, transfer);
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->initialPlanRequestComplete(), 10000);
    if (transfer.startsWith(QStringLiteral("upload home")) || transfer == QStringLiteral("download home")) {
        QGeoCoordinate home(47.3977, 8.5456, 488.0);
        _vehicle->_setHomePosition(home);
        ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
        ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
        _vehicle->_setUnderway(true);
    }
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QVERIFY(_masterController->saveToFile(tempDir.filePath(QStringLiteral("plan.plan"))));

    MissionController* const mission = _masterController->missionController();
    const int originalCount = mission->visualItems()->count();
    QSignalSpy missionError(_vehicle->missionManager(), &MissionManager::error);
    if (transfer == QStringLiteral("upload unsaved")) {
        QVERIFY(mission->insertSimpleMissionItem(QGeoCoordinate(47.662, -122.100), originalCount, false));
    }
    if (transfer.startsWith(QStringLiteral("download"))) {
        GeoFenceController* const fence = _masterController->geoFenceController();
        const QGeoCoordinate center(47.3977, 8.5456);
        if (transfer == QStringLiteral("download home empty mission")) {
            mission->removeAll();
        }
        fence->addInclusionCircle(center.atDistanceAndAzimuth(200, 315), center.atDistanceAndAzimuth(200, 135));
        _masterController->sendToVehicle();
        QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());
        if (transfer == QStringLiteral("download home empty mission")) {
            _masterController->removeAll();
        }
        QGeoCoordinate newHome(48.0, 9.0, 500.0);
        bool editApplied = transfer == QStringLiteral("download");
        const auto missionConnection = connect(mission, &MissionController::newItemsFromVehicle, this, [&] {
            if (transfer == QStringLiteral("download home")) {
                _vehicle->_setUnderway(true);
                _vehicle->_setHomePosition(newHome);
                editApplied = mission->plannedHomePosition() == newHome;
            } else if (transfer == QStringLiteral("download home empty mission")) {
                mission->setHomePosition(newHome);
                editApplied = mission->plannedHomePosition() == newHome;
            }
        });
        const auto fenceConnection = connect(fence, &GeoFenceController::loadComplete, this, [&] {
            if (transfer == QStringLiteral("download fence")) {
                fence->addInclusionCircle(center.atDistanceAndAzimuth(300, 315), center.atDistanceAndAzimuth(300, 135));
                editApplied = fence->circles()->count() == 2;
            }
        });
        const auto disconnectGuard = qScopeGuard([&] {
            disconnect(missionConnection);
            disconnect(fenceConnection);
        });
        _masterController->loadFromVehicle();
        QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), TestTimeout::longMs());
        QVERIFY(editApplied);
        QCOMPARE(_masterController->dirtyForSave(), transfer != QStringLiteral("download"));
        QCOMPARE(_masterController->dirtyForUpload(), transfer != QStringLiteral("download"));
        return;
    }
    if (transfer == QStringLiteral("background")) {
        _vehicle->missionManager()->loadFromVehicle();
        QVERIFY(_masterController->syncInProgress());
        _masterController->_loadSequence = PlanMasterController::SyncSequence::InitialPlanLoad;
        QVERIFY(mission->insertSimpleMissionItem(QGeoCoordinate(47.662, -122.100), originalCount, false));
    } else {
        if (transfer.endsWith(QStringLiteral("error"))) {
            ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression(QStringLiteral("Mission transfer failed")));
            ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression(QStringLiteral("Mission transfer failed")));
            _mockLink->setMissionItemFailureMode(MockLinkMissionItemHandler::FailWriteRequest0ErrorAck, MAV_MISSION_ERROR);
        }
        _masterController->sendToVehicle();
        QVERIFY(_masterController->syncInProgress());
        if (transfer.startsWith(QStringLiteral("upload home"))) {
            QGeoCoordinate home = transfer == QStringLiteral("upload home altitude") ? QGeoCoordinate(47.3977, 8.5456, 500.0) : QGeoCoordinate(48.0, 9.0, 500.0);
            _vehicle->_setHomePosition(home);
            if (transfer == QStringLiteral("upload home saved")) {
                QVERIFY(_masterController->saveToFile(tempDir.filePath(QStringLiteral("plan.plan"))));
            }
        }
    }
    QTRY_VERIFY_WITH_TIMEOUT(!_masterController->syncInProgress(), 10000);
    if (transfer.endsWith(QStringLiteral("error"))) {
        QCOMPARE(missionError.count(), 1);
    }
    QCOMPARE(mission->visualItems()->count(), originalCount + (transfer == QStringLiteral("background") || transfer == QStringLiteral("upload unsaved") ? 1 : 0));
    QCOMPARE(
        _masterController->dirtyForSave(), transfer != QStringLiteral("upload") && transfer != QStringLiteral("upload home saved") && transfer != QStringLiteral("upload error"));
    QCOMPARE(_masterController->dirtyForUpload(), transfer != QStringLiteral("upload") && transfer != QStringLiteral("upload unsaved"));
    if (transfer == QStringLiteral("upload unsaved")) {
        // The plan is still unsaved, so the next edit does not change dirtyForSave
        QVERIFY(mission->insertSimpleMissionItem(QGeoCoordinate(47.663, -122.099), originalCount + 1, false));
        QVERIFY(_masterController->dirtyForUpload());
    }
}

void PlanMasterControllerTest::_testDirtyFlagsMatrix_data()
{
    // Dirty-state transition matrix ("unchanged" means preserve prior value):
    //
    // | State \ Action | Upload OK | Clear | SaveDirty=true | Load plan | Save file OK | Clear save-dirty | Download w/ items | Download empty |
    // |----------------|-----------|-------|----------------|-----------|--------------|------------------|-------------------|----------------|
    // | dirtyForSave   | unchanged | false | true           | false     | false        | false            | false             | false          |
    // | dirtyForUpload | false     | false | true           | true      | unchanged    | unchanged        | false             | false          |

    // Data columns:
    //  - scenario: DirtyScenario enum value selecting which action path to execute
    //  - initialDirtyForSave: initial dirtyForSave state before action (DirtyStateTrue/False)
    //  - initialDirtyForUpload: initial dirtyForUpload state before action (DirtyStateTrue/False)
    //  - expectedDirtyForSave: expected final dirtyForSave state (DirtyState)
    //  - expectedDirtyForUpload: expected final dirtyForUpload state (DirtyState)

    QTest::addColumn<int>("scenario");
    QTest::addColumn<int>("initialDirtyForSave");
    QTest::addColumn<int>("initialDirtyForUpload");
    QTest::addColumn<int>("expectedDirtyForSave");
    QTest::addColumn<int>("expectedDirtyForUpload");

    struct ScenarioExpectation
    {
        DirtyScenario scenario;
        const char* name;
        DirtyState expectedDirtyForSave;
        DirtyState expectedDirtyForUpload;
    };

    const QList<ScenarioExpectation> scenarioExpectations = {
        {UploadPreservesSaveDirty, "upload completion keeps save dirty", DirtyStateUnchanged, DirtyStateFalse},
        {UploadFalseOnPlanClear, "upload false on clear", DirtyStateFalse, DirtyStateFalse},
        {UploadTrueWhenSaveTrue, "upload true when save true", DirtyStateTrue, DirtyStateTrue},
        {UploadTrueOnNewPlanLoad, "upload true on new plan load", DirtyStateFalse, DirtyStateTrue},
        {SaveToFilePreservesUploadDirty, "saveToFile keeps upload dirty", DirtyStateFalse, DirtyStateUnchanged},
        {SaveFalseOnSuccessfulLoad, "save false on successful load", DirtyStateFalse, DirtyStateTrue},
        {ClearSaveDirtyPreservesUpload, "clear save dirty keeps upload", DirtyStateFalse, DirtyStateUnchanged},
        {DownloadWithItemsNotDirtyForSave, "download with items stays clean", DirtyStateFalse, DirtyStateFalse},
        {DownloadEmptyNotDirtyForSave, "download empty keeps save clean", DirtyStateFalse, DirtyStateFalse},
    };

    const QList<DirtyState> initialStates = {
        DirtyStateFalse,
        DirtyStateTrue,
    };

    for (const ScenarioExpectation& expectation : scenarioExpectations) {
        for (const DirtyState initialDirtyForSave : initialStates) {
            for (const DirtyState initialDirtyForUpload : initialStates) {
                DirtyState expectedDirtyForSave = expectation.expectedDirtyForSave;
                DirtyState expectedDirtyForUpload = expectation.expectedDirtyForUpload;

                if ((expectation.scenario == UploadTrueWhenSaveTrue) && (initialDirtyForSave == DirtyStateTrue)) {
                    // _setDirtyForSave(true) only drives dirtyForUpload when dirtyForSave transitions false->true.
                    // If dirtyForSave already starts true, dirtyForUpload is preserved.
                    expectedDirtyForUpload = DirtyStateUnchanged;
                }

                const QString rowName =
                    QStringLiteral("%1 [init save=%2 upload=%3]")
                        .arg(expectation.name)
                        .arg(initialDirtyForSave == DirtyStateTrue ? QStringLiteral("true") : QStringLiteral("false"))
                        .arg(initialDirtyForUpload == DirtyStateTrue ? QStringLiteral("true") : QStringLiteral("false"));
                QTest::newRow(rowName.toLatin1().constData())
                    << +expectation.scenario << +initialDirtyForSave << +initialDirtyForUpload << +expectedDirtyForSave << +expectedDirtyForUpload;
            }
        }
    }
}

void PlanMasterControllerTest::_testDirtyFlagsMatrix()
{
    QFETCH(int, scenario);
    QFETCH(int, initialDirtyForSave);
    QFETCH(int, initialDirtyForUpload);
    QFETCH(int, expectedDirtyForSave);
    QFETCH(int, expectedDirtyForUpload);

    QVERIFY(initialDirtyForSave != DirtyStateUnchanged);
    QVERIFY(initialDirtyForUpload != DirtyStateUnchanged);

    // Pre-load items for scenarios that need containsItems() == true
    if (scenario == DownloadWithItemsNotDirtyForSave) {
        _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    }

    const auto dirtyStateToBool = [](int state) -> bool {
        switch (state) {
        case DirtyStateFalse:
            return false;
        case DirtyStateTrue:
            return true;
        default:
            Q_ASSERT(false);  // Invalid test data
            return false;
        }
    };

    _masterController->_setDirtyForSaveUnitTest(dirtyStateToBool(initialDirtyForSave));
    _masterController->_setDirtyForUploadUnitTest(dirtyStateToBool(initialDirtyForUpload));

    const bool initialDirtyForSaveBool = _masterController->dirtyForSave();
    const bool initialDirtyForUploadBool = _masterController->dirtyForUpload();

    QSignalSpy dirtyForSaveChangedSpy(_masterController, &PlanMasterController::dirtyForSaveChanged);
    QSignalSpy dirtyForUploadChangedSpy(_masterController, &PlanMasterController::dirtyForUploadChanged);

    switch (scenario) {
    case UploadPreservesSaveDirty:
        _masterController->_sendSequence = PlanMasterController::SyncSequence::RallyPoints;
        _masterController->_sendRallyPointsComplete();
        break;
    case UploadFalseOnPlanClear:
        _masterController->removeAll();
        break;
    case UploadTrueWhenSaveTrue:
        _masterController->_setDirtyForSave(true);
        break;
    case UploadTrueOnNewPlanLoad:
        _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
        break;
    case SaveToFilePreservesUploadDirty: {
        const QString saveFile = QDir::temp().filePath(QStringLiteral("qgc_planmaster_test_%1.plan").arg(QDateTime::currentMSecsSinceEpoch()));
        QVERIFY(_masterController->saveToFile(saveFile));
        QFile::remove(saveFile);
        break;
    }
    case SaveFalseOnSuccessfulLoad:
        _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
        break;
    case ClearSaveDirtyPreservesUpload:
        _masterController->_setDirtyForSave(false);
        break;
    case DownloadWithItemsNotDirtyForSave: {
        QVERIFY(_masterController->containsItems());
        _masterController->_loadSequence = PlanMasterController::SyncSequence::RallyPoints;
        _masterController->_loadRallyPointsComplete();
        break;
    }
    case DownloadEmptyNotDirtyForSave: {
        QVERIFY(!_masterController->containsItems());
        _masterController->_loadSequence = PlanMasterController::SyncSequence::RallyPoints;
        _masterController->_loadRallyPointsComplete();
        break;
    }
    }

    const auto resolveExpected = [](int expectedState, bool unchangedValue) -> bool {
        switch (expectedState) {
        case DirtyStateFalse:
            return false;
        case DirtyStateTrue:
            return true;
        case DirtyStateUnchanged:
            return unchangedValue;
        }
        return unchangedValue;
    };

    const bool expectedDirtyForSaveBool = resolveExpected(expectedDirtyForSave, initialDirtyForSaveBool);
    const bool expectedDirtyForUploadBool = resolveExpected(expectedDirtyForUpload, initialDirtyForUploadBool);
    const int expectedDirtyForSaveSignalCount = (expectedDirtyForSaveBool != initialDirtyForSaveBool) ? 1 : 0;
    const int expectedDirtyForUploadSignalCount = (expectedDirtyForUploadBool != initialDirtyForUploadBool) ? 1 : 0;

    QCOMPARE(_masterController->dirtyForSave(), expectedDirtyForSaveBool);
    QCOMPARE(_masterController->dirtyForUpload(), expectedDirtyForUploadBool);

    QCOMPARE(dirtyForSaveChangedSpy.count(), expectedDirtyForSaveSignalCount);
    QCOMPARE(dirtyForUploadChangedSpy.count(), expectedDirtyForUploadSignalCount);

    if (dirtyForSaveChangedSpy.count() > 0) {
        const QList<QVariant>& args = dirtyForSaveChangedSpy.at(dirtyForSaveChangedSpy.count() - 1);
        QCOMPARE(args.count(), 1);
        QCOMPARE(args.first().toBool(), _masterController->dirtyForSave());
    }

    if (dirtyForUploadChangedSpy.count() > 0) {
        const QList<QVariant>& args = dirtyForUploadChangedSpy.at(dirtyForUploadChangedSpy.count() - 1);
        QCOMPARE(args.count(), 1);
        QCOMPARE(args.first().toBool(), _masterController->dirtyForUpload());
    }
}

void PlanMasterControllerTest::_testFileAssociationSetOnLoad()
{
    QSignalSpy currentFileSpy(_masterController, &PlanMasterController::currentPlanFileChanged);

    // Before load, file association should be empty
    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");

    // After successful load, the file association should be set
    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));
    QVERIFY(currentFileSpy.count() >= 1);
}

void PlanMasterControllerTest::_testFailedLoadClearsFileAssociation()
{
    struct MalformedFileCase
    {
        const char* fileName;
        const char* contents;
    };
    const QList<MalformedFileCase> malformedCases = {
        {"Malformed.waypoints", "not a mission file"},  // Text parse failure
        {"Malformed.plan", "{ not valid json"},         // JSON validation failure
    };

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    for (const MalformedFileCase& malformedCase : malformedCases) {
        const QString context = QString::fromLatin1(malformedCase.fileName);

        _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
        QVERIFY2(!_masterController->currentPlanFile().isEmpty(), qPrintable(context));

        const QString malformedPath = tempDir.filePath(context);
        QFile malformedFile(malformedPath);
        QVERIFY2(malformedFile.open(QIODevice::WriteOnly), qPrintable(context));
        QVERIFY2(malformedFile.write(malformedCase.contents) != -1, qPrintable(context));
        malformedFile.close();

        // A failed load clears the file association
        expectLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("Error loading Plan file"));
        _masterController->loadFromFile(malformedPath);
        verifyExpectedLogMessage();

        QVERIFY2(_masterController->currentPlanFile().isEmpty(), qPrintable(context));
        QVERIFY2(_masterController->currentPlanFileName().isEmpty(), qPrintable(context));
    }
}

void PlanMasterControllerTest::_testDownloadClearsFileAssociation()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    // Download completion replaces editor contents with the vehicle's plan, so the
    // previous file association no longer describes what is in the editor
    _masterController->_loadSequence = PlanMasterController::SyncSequence::RallyPoints;
    _masterController->_loadRallyPointsComplete();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());
    QVERIFY(!_masterController->dirtyForSave());
    QVERIFY(!_masterController->dirtyForUpload());
}

void PlanMasterControllerTest::_testBackgroundSyncPreservesFileAssociation()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    _masterController->_setDirtyForSaveUnitTest(true);

    // Manager loadComplete also fires for the automatic download at vehicle connect. When no
    // download was requested the editor contents are preserved, so the file association and
    // dirty state must survive.
    _masterController->_loadRallyPointsComplete();

    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));
    QVERIFY(_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testUnrequestedSendCompletePreservesDirtyForUpload()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(_masterController->dirtyForUpload());

    // Manager sendComplete can fire for sends this controller did not request (Fly view and
    // Plan view controllers share the same vehicle managers), so dirtyForUpload must survive.
    _masterController->_sendRallyPointsComplete();

    QVERIFY(_masterController->dirtyForUpload());
}

void PlanMasterControllerTest::_testStaleInitialPlanLoadRallyCompletePreservesPlan()
{
    // A rally-unsupported vehicle never emits rally loadComplete during initial connect, so the
    // sequence can still be InitialPlanLoad long after the download. A later unrelated rally
    // completion must not clear a newly opened plan.
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    _masterController->_loadSequence = PlanMasterController::SyncSequence::InitialPlanLoad;
    _masterController->_loadRallyPointsComplete();

    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));
}

void PlanMasterControllerTest::_testShowPlanFromVehicleClearsFileAssociation()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_masterController->managerVehicle()->initialPlanRequestComplete(), 10000);

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    // Showing the vehicle's plan replaces the editor contents, so the previous file
    // association no longer describes them
    _masterController->_showPlanFromManagerVehicle();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(!_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testFileAssociationClearedOnRemoveAll()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    QSignalSpy currentFileSpy(_masterController, &PlanMasterController::currentPlanFileChanged);

    _masterController->removeAll();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());
    QVERIFY(currentFileSpy.count() >= 1);
}

void PlanMasterControllerTest::_testFileAssociationClearedOnRemoveAllFromVehicle()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    QSignalSpy currentFileSpy(_masterController, &PlanMasterController::currentPlanFileChanged);

    _masterController->removeAllFromVehicle();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());
    QVERIFY(currentFileSpy.count() >= 1);
}

void PlanMasterControllerTest::_testSaveUpdatesFileName()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));

    // Save to a completely different path
    const QString saveFile = QDir::temp().filePath(QStringLiteral("qgc_planmaster_rename_%1.plan").arg(QDateTime::currentMSecsSinceEpoch()));
    QVERIFY(_masterController->saveToFile(saveFile));

    // Name should now reflect the new file base name
    QCOMPARE(_masterController->currentPlanFileName(), QFileInfo(saveFile).completeBaseName());

    // Clean up
    QFile::remove(saveFile);
}

void PlanMasterControllerTest::_testTemplateModeHidesTemplatesOnPlanCreatorSelection()
{
    // Initial state: empty plan → templates shown
    QVERIFY(_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    // User selects a plan creator (e.g. Survey) — adds items to the plan
    SurveyPlanCreator creator(_masterController);
    creator.createPlan(QGeoCoordinate(47.0, -122.0));

    QVERIFY(_masterController->containsItems());
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testTemplateModeHidesTemplatesOnFileLoad()
{
    // Initial state: empty plan, not manual creation → templates shown
    QVERIFY(_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");

    QVERIFY(_masterController->containsItems());
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testTemplateModeRestoredOnRemoveAll()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    _masterController->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testTemplateModeRestoredOnIndividualItemRemoval()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    _masterController->missionController()->removeAll();
    _masterController->geoFenceController()->removeAll();
    _masterController->rallyPointController()->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);

    // A template replaces the whole plan, which a breach return point alone already is
    _masterController->geoFenceController()->setBreachReturnPoint(QGeoCoordinate(47.0, -122.0, 50.0));
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 2);
    _masterController->geoFenceController()->setBreachReturnPoint(QGeoCoordinate());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 3);
}

void PlanMasterControllerTest::_testManualCreationHidesTemplates()
{
    // Initial state: empty plan → templates shown
    QVERIFY(_masterController->showCreateFromTemplate());
    QVERIFY(!_masterController->userSelectedManualCreation());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);
    QSignalSpy spyManual(_masterController, &PlanMasterController::userSelectedManualCreationChanged);

    // User clicks "No Template" — hides templates even though plan is empty
    _masterController->setUserSelectedManualCreation(true);

    QVERIFY(_masterController->userSelectedManualCreation());
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);

    // Setting the same value again should not re-emit
    _masterController->setUserSelectedManualCreation(true);
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);
}

void PlanMasterControllerTest::_testManualCreationRestoredOnRemoveAll()
{
    _masterController->setUserSelectedManualCreation(true);
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);
    QSignalSpy spyManual(_masterController, &PlanMasterController::userSelectedManualCreationChanged);

    _masterController->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(!_masterController->userSelectedManualCreation());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);
}

void PlanMasterControllerTest::_testManualCreationRestoredOnIndividualItemRemoval()
{
    _masterController->setUserSelectedManualCreation(true);
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);
    QSignalSpy spyManual(_masterController, &PlanMasterController::userSelectedManualCreationChanged);

    _masterController->missionController()->removeAll();
    _masterController->geoFenceController()->removeAll();
    _masterController->rallyPointController()->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(!_masterController->userSelectedManualCreation());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);
}

void PlanMasterControllerTest::_testPlanCreatorsFiltered()
{
    PlanMasterController multiRotorController(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    multiRotorController.setFlyView(false);
    multiRotorController.start();

    PlanMasterController fixedWingController(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);
    fixedWingController.setFlyView(false);
    fixedWingController.start();

    StructureScanPlanCreator structureScan(&multiRotorController);
    QVERIFY(structureScan.supportsVehicleClass(QGCMAVLink::VehicleClassMultiRotor));
    QVERIFY(structureScan.supportsVehicleClass(QGCMAVLink::VehicleClassVTOL));
    QVERIFY(!structureScan.supportsVehicleClass(QGCMAVLink::VehicleClassFixedWing));

    for (PlanMasterController* controller : {&multiRotorController, &fixedWingController}) {
        const QList<PlanCreator*> creators = QGCCorePlugin::instance()->planCreators(controller);
        QStringList expectedNames;
        for (const PlanCreator* creator : creators) {
            if (creator->supportsVehicleClass(controller->managerVehicle()->vehicleClass())) {
                expectedNames.append(creator->property("name").toString());
            }
        }
        qDeleteAll(creators);

        QVERIFY(controller->planCreators());
        QStringList actualNames;
        for (int i = 0; i < controller->planCreators()->count(); i++) {
            const PlanCreator* creator = controller->planCreators()->value<PlanCreator*>(i);
            QVERIFY(creator);
            actualNames.append(creator->property("name").toString());
        }
        QCOMPARE(actualNames, expectedNames);
    }
}

void PlanMasterControllerTest::_loadedSurveyRebuildsOnlyOnFenceEdit_data()
{
    QTest::addColumn<bool>("deleteFence");
    QTest::newRow("kept-as-saved") << false;
    QTest::newRow("rebuilt-when-only-fence-deleted") << true;
}

void PlanMasterControllerTest::_loadedSurveyRebuildsOnlyOnFenceEdit()
{
    QFETCH(bool, deleteFence);

    const QGeoCoordinate center(47.0, -122.0);
    const auto square = [&center](double cornerDistance) {
        return QList<QGeoCoordinate>{center.atDistanceAndAzimuth(cornerDistance, 315), center.atDistanceAndAzimuth(cornerDistance, 45),
                                     center.atDistanceAndAzimuth(cornerDistance, 135), center.atDistanceAndAzimuth(cornerDistance, 225)};
    };
    const auto findSurvey = [](PlanMasterController& controller) {
        SurveyComplexItem* survey = nullptr;
        QmlObjectListModel* const visualItems = controller.missionController()->visualItems();
        for (int i = 0; i < visualItems->count(); i++) {
            if (auto* const item = visualItems->value<SurveyComplexItem*>(i)) {
                survey = item;
            }
        }
        return survey;
    };

    _masterController->missionController()->setHomePosition(center.atDistanceAndAzimuth(300, 200));
    SurveyPlanCreator creator(_masterController);
    creator.createPlan(center);
    SurveyComplexItem* const survey = findSurvey(*_masterController);
    QVERIFY(survey);
    survey->surveyAreaPolygon()->appendVertices(square(100));
    const qsizetype unfencedPointCount = survey->visualTransectPoints().count();
    auto* const fence = new QGCFencePolygon(false /* inclusion */, _masterController->geoFenceController());
    fence->appendVertices(square(20));
    _masterController->geoFenceController()->polygons()->append(fence);
    const QVariantList savedTransectPoints = survey->visualTransectPoints();
    QVERIFY(savedTransectPoints.count() != unfencedPointCount);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString planFile = tempDir.filePath(QStringLiteral("fence.plan"));
    QVERIFY(_masterController->saveToFile(planFile));

    PlanMasterController loadController(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    loadController.setFlyView(false);
    loadController.start();
    loadController.loadFromFile(planFile);
    SurveyComplexItem* const loadedSurvey = findSurvey(loadController);
    QVERIFY(loadedSurvey);
    QCOMPARE(loadController.geoFenceController()->polygons()->count(), 1);

    // The entry indices are only known once the transects are rebuilt
    QVERIFY(loadedSurvey->visualTransectEntryIndices().isEmpty());
    QCOMPARE(loadedSurvey->visualTransectPoints().count(), savedTransectPoints.count());
    QVERIFY(!loadController.dirtyForSave());

    if (deleteFence) {
        loadController.geoFenceController()->deletePolygon(0);
        QVERIFY(!loadedSurvey->visualTransectEntryIndices().isEmpty());
        QCOMPARE(loadedSurvey->visualTransectPoints().count(), unfencedPointCount);
    }
}

void PlanMasterControllerTest::_planCreatorKeepsHomePosition_data()
{
    QTest::addColumn<QString>("creatorName");
    QTest::addColumn<bool>("homeFromVehicle");
    QTest::newRow("survey") << QStringLiteral("Survey") << false;
    QTest::newRow("corridorScan") << QStringLiteral("Corridor Scan") << false;
    QTest::newRow("structureScan") << QStringLiteral("Structure Scan") << false;
    QTest::newRow("survey-home-from-vehicle") << QStringLiteral("Survey") << true;
}

void PlanMasterControllerTest::_planCreatorKeepsHomePosition()
{
    QFETCH(QString, creatorName);
    QFETCH(bool, homeFromVehicle);

    PlanMasterController controller(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    controller.setFlyView(false);
    controller.start();
    MissionController* const missionController = controller.missionController();

    PlanCreator* creator = nullptr;
    for (int i = 0; i < controller.planCreators()->count(); i++) {
        PlanCreator* const candidate = controller.planCreators()->value<PlanCreator*>(i);
        if (candidate->property("name").toString() == creatorName) {
            creator = candidate;
        }
    }
    QVERIFY(creator);

    // The templates are only offered once home is set, away from where the plan is created
    QGeoCoordinate home(47.1, -122.1, 10.0);
    if (homeFromVehicle) {
        Vehicle* const vehicle = controller.managerVehicle();
        vehicle->_setHomePosition(home);
        ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
        ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
        vehicle->_setUnderway(true);
        QVERIFY(missionController->homePositionFromVehicle());
    } else {
        missionController->setHomePosition(home);
    }
    creator->createPlan(QGeoCoordinate(47.0, -122.0));

    QCOMPARE(missionController->plannedHomePosition(), home);
    QCOMPARE(missionController->homePositionFromVehicle(), homeFromVehicle);
    const TakeoffMissionItem* const takeoffItem = missionController->takeoffMissionItem();
    QVERIFY(takeoffItem);
    QVERIFY(takeoffItem->coordinate().isValid());
}

void PlanMasterControllerTest::_testEditMarksDirtyForSave_data()
{
    QTest::addColumn<bool>("reloadAfterSave");
    QTest::addColumn<QString>("editTarget");

    for (const bool reload : {false, true}) {
        for (const QString& target :
             {QStringLiteral("waypoint"), QStringLiteral("fencePolygon"), QStringLiteral("fenceCircle"), QStringLiteral("rallyPoint"), QStringLiteral("rallyPointFact")}) {
            QTest::newRow(qPrintable(QStringLiteral("%1, %2").arg(reload ? "after load" : "after save", target))) << reload << target;
        }
    }
}

void PlanMasterControllerTest::_testEditMarksDirtyForSave()
{
    QFETCH(bool, reloadAfterSave);
    QFETCH(QString, editTarget);

    const QGeoCoordinate center(47.3977, 8.5456);
    MissionController* const missionController = _masterController->missionController();
    GeoFenceController* const geoFenceController = _masterController->geoFenceController();
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    missionController->setHomePosition(center);
    QVERIFY(missionController->insertSimpleMissionItem(center.atDistanceAndAzimuth(200, 0), 1, false));
    geoFenceController->addInclusionPolygon(center.atDistanceAndAzimuth(500, 315), center.atDistanceAndAzimuth(500, 135));
    geoFenceController->addInclusionCircle(center.atDistanceAndAzimuth(300, 315), center.atDistanceAndAzimuth(300, 135));
    rallyPointController->addPoint(center.atDistanceAndAzimuth(100, 180));
    QVERIFY(_masterController->dirtyForSave());

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString planFile = tempDir.filePath(QStringLiteral("edit.plan"));
    QVERIFY(_masterController->saveToFile(planFile));
    if (reloadAfterSave) {
        _masterController->removeAll();
        _masterController->loadFromFile(planFile);
        QCOMPARE(missionController->visualItems()->count(), 2);
        QCOMPARE(geoFenceController->polygons()->count(), 1);
        QCOMPARE(geoFenceController->circles()->count(), 1);
        QCOMPARE(rallyPointController->points()->count(), 1);
    }
    QVERIFY(!_masterController->dirtyForSave());

    if (editTarget == QStringLiteral("waypoint")) {
        SimpleMissionItem* const waypoint = missionController->visualItems()->value<SimpleMissionItem*>(1);
        QVERIFY(waypoint);
        waypoint->altitude()->setRawValue(waypoint->altitude()->rawValue().toDouble() + 10);
    } else if (editTarget == QStringLiteral("fencePolygon")) {
        QGCMapPolygon* const polygon = geoFenceController->polygons()->value<QGCMapPolygon*>(0);
        QVERIFY(polygon);
        polygon->adjustVertex(0, polygon->vertexCoordinate(0).atDistanceAndAzimuth(50, 0));
    } else if (editTarget == QStringLiteral("fenceCircle")) {
        QGCMapCircle* const circle = geoFenceController->circles()->value<QGCMapCircle*>(0);
        QVERIFY(circle);
        circle->radius()->setRawValue(circle->radius()->rawValue().toDouble() + 50);
    } else if (editTarget == QStringLiteral("rallyPointFact")) {
        // The rally point editor writes these Facts directly
        RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(0);
        QVERIFY(rallyPoint);
        Fact* const altitudeFact = rallyPoint->altitude();
        altitudeFact->setRawValue(altitudeFact->rawValue().toDouble() + 10);
    } else {
        RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(0);
        QVERIFY(rallyPoint);
        rallyPoint->setCoordinate(rallyPoint->coordinate().atDistanceAndAzimuth(50, 0));
    }

    QVERIFY(_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testRallyPointFileFrames_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<bool>("expectLoaded");
    QTest::addColumn<QList<int>>("expectedFrames");

    const int relative = QGroundControlQmlGlobal::AltitudeFrameRelative;
    const int absolute = QGroundControlQmlGlobal::AltitudeFrameAbsolute;
    const int terrain = QGroundControlQmlGlobal::AltitudeFrameTerrain;

    // Frames are stored as MAV_FRAME numbers: 0 global (AMSL), 3 global relative alt, 10 global terrain alt
    QTest::newRow("version 3 keeps each frame") << QByteArray(R"({"version":3,"points":[
               {"coordinate":[47.1,8.1,10],"frame":3},
               {"coordinate":[47.2,8.2,500],"frame":0},
               {"coordinate":[47.3,8.3,20],"frame":10}]})")
                                                << true << QList<int>{relative, absolute, terrain};
    QTest::newRow("version 2 has no frames so it is relative") << QByteArray(R"({"version":2,"points":[[47.1,8.1,10],[47.2,8.2,20]]})") << true << QList<int>{relative, relative};
    QTest::newRow("version 3 unsupported frame") << QByteArray(R"({"version":3,"points":[{"coordinate":[47.1,8.1,10],"frame":1}]})") << false << QList<int>{};
    QTest::newRow("version 3 missing frame") << QByteArray(R"({"version":3,"points":[{"coordinate":[47.1,8.1,10]}]})") << false << QList<int>{};
    QTest::newRow("version 3 point is not an object") << QByteArray(R"({"version":3,"points":[[47.1,8.1,10]]})") << false << QList<int>{};
    QTest::newRow("newer version") << QByteArray(R"({"version":4,"points":[]})") << false << QList<int>{};
}

void PlanMasterControllerTest::_testRallyPointFileFrames()
{
    QFETCH(QByteArray, json);
    QFETCH(bool, expectLoaded);
    QFETCH(QList<int>, expectedFrames);

    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    QString errorString;

    QCOMPARE(rallyPointController->load(QJsonDocument::fromJson(json).object(), errorString), expectLoaded);
    QCOMPARE(errorString.isEmpty(), expectLoaded);
    if (!expectLoaded) {
        return;
    }

    QCOMPARE(rallyPointController->points()->count(), expectedFrames.count());
    for (int i = 0; i < expectedFrames.count(); i++) {
        const RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(i);
        QVERIFY(rallyPoint);
        QCOMPARE(int(rallyPoint->altitudeFrame()), expectedFrames[i]);
    }
}

void PlanMasterControllerTest::_testRallyPointFramesSurviveSave()
{
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    rallyPointController->points()->append(new RallyPoint(QGeoCoordinate(47.1, 8.1, 10), QGroundControlQmlGlobal::AltitudeFrameRelative, rallyPointController));
    rallyPointController->points()->append(new RallyPoint(QGeoCoordinate(47.2, 8.2, 500), QGroundControlQmlGlobal::AltitudeFrameAbsolute, rallyPointController));

    QJsonObject json;
    rallyPointController->save(json);
    QString errorString;
    QVERIFY2(rallyPointController->load(json, errorString), qPrintable(errorString));

    QCOMPARE(rallyPointController->points()->count(), 2);
    const RallyPoint* const relativePoint = rallyPointController->points()->value<RallyPoint*>(0);
    const RallyPoint* const absolutePoint = rallyPointController->points()->value<RallyPoint*>(1);
    QCOMPARE(int(relativePoint->altitudeFrame()), int(QGroundControlQmlGlobal::AltitudeFrameRelative));
    QCOMPARE(relativePoint->coordinate().altitude(), 10.0);
    QCOMPARE(int(absolutePoint->altitudeFrame()), int(QGroundControlQmlGlobal::AltitudeFrameAbsolute));
    QCOMPARE(absolutePoint->coordinate().altitude(), 500.0);
}

void PlanMasterControllerTest::_testRallyPointDefaultAltitude_data()
{
    QTest::addColumn<int>("firmwareType");
    QTest::addColumn<double>("expectedFirstAltitude");
    QTest::addColumn<double>("expectedAltitude");
    QTest::addColumn<int>("expectedFrame");

    const double missionAltitude = SettingsManager::instance()->appSettings()->defaultMissionItemAltitude()->rawValue().toDouble();

    // ArduPilot altitudes are flight altitudes: the first point uses the default mission altitude and the next
    // point starts from the previous one
    QTest::newRow("ArduPilot first point uses the default mission altitude, then copies the previous")
        << int(MAV_AUTOPILOT_ARDUPILOTMEGA) << missionAltitude << 77.0 << int(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
    // PX4 altitudes are ground heights that differ per point, so the previous value must not be reused
    QTest::newRow("PX4 starts every point from the default") << int(MAV_AUTOPILOT_PX4) << RallyPoint::getDefaultFactAltitude() << RallyPoint::getDefaultFactAltitude()
                                                             << int(QGroundControlQmlGlobal::AltitudeFrameRelative);
}

void PlanMasterControllerTest::_testRallyPointDefaultAltitude()
{
    QFETCH(int, firmwareType);
    QFETCH(double, expectedFirstAltitude);
    QFETCH(double, expectedAltitude);
    QFETCH(int, expectedFrame);

    PlanMasterController* const masterController = new PlanMasterController(static_cast<MAV_AUTOPILOT>(firmwareType), MAV_TYPE_QUADROTOR, this);
    RallyPointController* const rallyPointController = masterController->rallyPointController();
    const QGeoCoordinate coordinate(47.3977, 8.5456);

    rallyPointController->addPoint(coordinate);
    RallyPoint* const firstPoint = rallyPointController->points()->value<RallyPoint*>(0);
    QVERIFY(firstPoint);
    QCOMPARE(firstPoint->coordinate().altitude(), expectedFirstAltitude);
    firstPoint->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
    firstPoint->setCoordinate(QGeoCoordinate(coordinate.latitude(), coordinate.longitude(), 77.0));

    rallyPointController->addPoint(coordinate.atDistanceAndAzimuth(100, 0));

    const RallyPoint* const secondPoint = rallyPointController->points()->value<RallyPoint*>(1);
    QVERIFY(secondPoint);
    QCOMPARE(secondPoint->coordinate().altitude(), expectedAltitude);
    QCOMPARE(int(secondPoint->altitudeFrame()), expectedFrame);

    delete masterController;
}

void PlanMasterControllerTest::_testRallyPointFramesSurviveVehicleRoundTrip()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->initialPlanRequestComplete(), 10000);

    RallyPointManager* const rallyPointManager = _vehicle->rallyPointManager();
    QSignalSpy sendSpy(rallyPointManager, &RallyPointManager::sendComplete);
    QSignalSpy loadSpy(rallyPointManager, &RallyPointManager::loadComplete);

    const QList<RallyPointData> sentPoints = {
        {QGeoCoordinate(47.1, 8.1, 10), MAV_FRAME_GLOBAL_RELATIVE_ALT},
        {QGeoCoordinate(47.2, 8.2, 500), MAV_FRAME_GLOBAL},
    };
    rallyPointManager->sendToVehicle(sentPoints);
    QTRY_COMPARE_WITH_TIMEOUT(sendSpy.count(), 1, 10000);
    QVERIFY(!sendSpy.first().at(0).toBool());

    loadSpy.clear();
    rallyPointManager->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!loadSpy.isEmpty(), 10000);

    const QList<RallyPointData> loadedPoints = rallyPointManager->points();
    QCOMPARE(loadedPoints.count(), sentPoints.count());
    for (int i = 0; i < sentPoints.count(); i++) {
        QCOMPARE(loadedPoints[i].coordinate.altitude(), sentPoints[i].coordinate.altitude());
        QCOMPARE(int(loadedPoints[i].frame), int(sentPoints[i].frame));
    }
}

void PlanMasterControllerTest::_testPendingRallyTerrainBlocksSaveAndUpload()
{
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));

    rallyPointController->addPoint(QGeoCoordinate(47.3977, 8.5456));
    RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(0);
    QVERIFY(rallyPoint);
    rallyPoint->useTerrainAltitude();
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::NotReadyForSaveTerrain));

    rallyPoint->altitude()->setRawValue(50.0);
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));
}

void PlanMasterControllerTest::_testFencePolygonTraceBlocksSaveAndUpload()
{
    const QGeoCoordinate center(47.3977, 8.5456);
    GeoFenceController* const geoFenceController = _masterController->geoFenceController();
    geoFenceController->addInclusionPolygon(center.atDistanceAndAzimuth(500, 315), center.atDistanceAndAzimuth(500, 135));
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));

    // Tracing starts by clearing the polygon, so a save or upload meanwhile would drop the fence
    QGCMapPolygon* const polygon = geoFenceController->polygons()->value<QGCMapPolygon*>(0);
    QVERIFY(polygon);
    polygon->setTraceMode(true);
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::NotReadyForSaveData));

    polygon->setTraceMode(false);
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));
}

#include "UnitTest.h"

UT_REGISTER_TEST(PlanMasterControllerTest, TestLabel::Integration, TestLabel::MissionManager)
