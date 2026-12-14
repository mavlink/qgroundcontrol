#include "MissionSettingsTest.h"

#include <QtTest/QSignalSpy>

#include "MissionSettingsItem.h"
#include "PlanMasterController.h"
#include "Vehicle.h"

void MissionSettingsTest::init()
{
    VisualMissionItemTest::init();
    _settingsItem = new MissionSettingsItem(planController(), false /* flyView */);
}

void MissionSettingsTest::cleanup()
{
    delete _settingsItem;
    VisualMissionItemTest::cleanup();
}

void MissionSettingsTest::_testCameraSectionDirty()
{
    CameraSection* cameraSection = _settingsItem->cameraSection();
    QVERIFY(!cameraSection->dirty());
    QVERIFY(!_settingsItem->dirty());
    // Dirtying the camera section should also dirty the item
    cameraSection->setDirty(true);
    QVERIFY(_settingsItem->dirty());
    // Clearing the dirty bit from the item should also clear the dirty bit on the camera section
    _settingsItem->setDirty(false);
    QVERIFY(!cameraSection->dirty());
}

void MissionSettingsTest::_testSpeedSectionDirty()
{
    SpeedSection* speedSection = _settingsItem->speedSection();
    QVERIFY(!speedSection->dirty());
    QVERIFY(!_settingsItem->dirty());
    // Dirtying the speed section should also dirty the item
    speedSection->setDirty(true);
    QVERIFY(_settingsItem->dirty());
    // Clearing the dirty bit from the item should also clear the dirty bit on the camera section
    _settingsItem->setDirty(false);
    QVERIFY(!speedSection->dirty());
}

void MissionSettingsTest::_testPlannedHomeFollowsUnderwayVehicle()
{
    Vehicle* const vehicle = planController()->managerVehicle();
    QGeoCoordinate vehicleHome(47.3977, 8.5456, 488.0);
    vehicle->_setHomePosition(vehicleHome);
    QSignalSpy fromVehicleSpy(_settingsItem, &MissionSettingsItem::homePositionFromVehicleChanged);

    QVERIFY(!_settingsItem->coordinate().isValid());
    vehicle->_setUnderway(true);
    QCOMPARE(_settingsItem->coordinate(), vehicleHome);
    QCOMPARE(_settingsItem->plannedHomePositionAltitude()->rawValue().toDouble(), 488.0);
    QVERIFY(_settingsItem->homePositionFromVehicle());
    QCOMPARE(fromVehicleSpy.count(), 1);

    emit _settingsItem->terrainAltitudeChanged(100.0);
    QCOMPARE(_settingsItem->coordinate().altitude(), 488.0);

    vehicleHome = QGeoCoordinate(47.3990, 8.5470, 495.0);
    vehicle->_setHomePosition(vehicleHome);
    QCOMPARE(_settingsItem->coordinate(), vehicleHome);

    vehicle->_setUnderway(false);
    QVERIFY(!_settingsItem->homePositionFromVehicle());
    QCOMPARE(fromVehicleSpy.count(), 2);
    QCOMPARE(_settingsItem->coordinate(), vehicleHome);

    // The answer to a terrain query made for the vehicle's home can arrive after the vehicle has stopped
    emit _settingsItem->terrainAltitudeChanged(100.0);
    QCOMPARE(_settingsItem->coordinate(), vehicleHome);

    _settingsItem->setCoordinate(QGeoCoordinate(47.4, 8.55));
    emit _settingsItem->terrainAltitudeChanged(100.0);
    QCOMPARE(_settingsItem->coordinate().altitude(), 100.0);

    // Once home has been moved away, the vehicle's altitude no longer describes that position
    _settingsItem->setCoordinate(QGeoCoordinate(vehicleHome.latitude(), vehicleHome.longitude()));
    emit _settingsItem->terrainAltitudeChanged(200.0);
    QCOMPARE(_settingsItem->coordinate().altitude(), 200.0);
}

#include "UnitTest.h"

UT_REGISTER_TEST(MissionSettingsTest, TestLabel::Unit, TestLabel::MissionManager)
