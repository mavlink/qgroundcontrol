#include "MissionControllerTestBase.h"

#include "AppSettings.h"
#include "FlightPathSegment.h"
#include "MissionController.h"
#include "MissionSettingsItem.h"
#include "MultiSignalSpy.h"
#include "PlanMasterController.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"

MissionControllerTestBase::MissionControllerTestBase() = default;
MissionControllerTestBase::~MissionControllerTestBase() = default;

void MissionControllerTestBase::cleanup()
{
    _masterController.reset();
    _missionController = nullptr;
    MissionControllerManagerTest::cleanup();
}

void MissionControllerTestBase::_initForFirmwareType(MAV_AUTOPILOT firmwareType)
{
    MissionControllerManagerTest::_initForFirmwareType(firmwareType);
    // Master controller pulls offline vehicle info from settings
    SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(firmwareType));
    _masterController = std::make_unique<PlanMasterController>();
    _startMasterController();
}

void MissionControllerTestBase::_initForVehicleType(MAV_AUTOPILOT firmwareType, MAV_TYPE vehicleType)
{
    _masterController = std::make_unique<PlanMasterController>(firmwareType, vehicleType);
    _startMasterController();
}

void MissionControllerTestBase::_startMasterController()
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
