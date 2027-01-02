#include "SimpleMissionItemTest.h"

#include <memory>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtPositioning/QGeoCoordinate>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "BaseClasses/TerrainTest.h"
#include "CameraSection.h"
#include "MissionCommandTree.h"
#include "MissionCommandUIInfo.h"
#include "MultiSignalSpy.h"
#include "PlanMasterController.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "SpeedSection.h"
#include "UnitTest.h"
#include "Vehicle.h"

void SimpleMissionItemTest::init()
{
    VisualMissionItemTest::init();
    MissionItem missionItem(
        1,           // sequence number
        MAV_CMD_NAV_WAYPOINT, MAV_FRAME_GLOBAL_RELATIVE_ALT,
        10.1234567,  // param 1-7
        20.1234567, 30.1234567, 40.1234567, 50.1234567, 60.1234567, 70.1234567,
        true,        // autoContinue
        false);      // isCurrentItem
    _simpleItem = new SimpleMissionItem(planController(), false /* flyView */, missionItem);
    // It's important to check that the right signals are emitted at the right time since that drives ui change.
    // It's also important to check that things are not being over-signalled when they should not be.
    _spySimpleItem = std::make_unique<MultiSignalSpy>();
    QVERIFY(_spySimpleItem->init(_simpleItem));
    MultiSignalSpy* visualSpy = nullptr;
    VisualMissionItemTest::_createSpy(_simpleItem, &visualSpy);
    _spyVisualItem.reset(visualSpy);
}

void SimpleMissionItemTest::cleanup()
{
    _spySimpleItem.reset();
    _spyVisualItem.reset();
    VisualMissionItemTest::cleanup();
    // _simpleItem is deleted when planController() is deleted
    _simpleItem = nullptr;
}

bool SimpleMissionItemTest::_classMatch(QGCMAVLinkTypes::VehicleClass_t vehicleClass, QGCMAVLinkTypes::VehicleClass_t testClass)
{
    return vehicleClass == QGCMAVLink::VehicleClassGeneric || vehicleClass == testClass;
}

void SimpleMissionItemTest::_testEditorFactsWorker(QGCMAVLinkTypes::VehicleClass_t vehicleClass, QGCMAVLinkTypes::VehicleClass_t vtolMode)
{
    TEST_DEBUG(QStringLiteral("vehicleClass:vtolMode %1 %2").arg(QGCMAVLink::vehicleClassToUserVisibleString(vehicleClass), QGCMAVLink::vehicleClassToUserVisibleString(vtolMode)));

    struct TestCase_t
    {
        MAV_CMD command;
        MAV_FRAME frame;
        double altValue;
        QGroundControlQmlGlobal::AltitudeFrame altFrame;
    };

    TestCase_t testCases[] = {
        {MAV_CMD_NAV_WAYPOINT, MAV_FRAME_GLOBAL_RELATIVE_ALT, 70.1234567, QGroundControlQmlGlobal::AltitudeFrameRelative},
        {MAV_CMD_NAV_LOITER_UNLIM, MAV_FRAME_GLOBAL, 70.1234567, QGroundControlQmlGlobal::AltitudeFrameAbsolute},
        {MAV_CMD_NAV_LOITER_TURNS, MAV_FRAME_GLOBAL_RELATIVE_ALT, 70.1234567, QGroundControlQmlGlobal::AltitudeFrameRelative},
        {MAV_CMD_NAV_LOITER_TIME, MAV_FRAME_GLOBAL, 70.1234567, QGroundControlQmlGlobal::AltitudeFrameAbsolute},
        {MAV_CMD_NAV_LAND, MAV_FRAME_GLOBAL_RELATIVE_ALT, 70.1234567, QGroundControlQmlGlobal::AltitudeFrameRelative},
        {MAV_CMD_NAV_TAKEOFF, MAV_FRAME_GLOBAL, 70.1234567, QGroundControlQmlGlobal::AltitudeFrameAbsolute},
        {MAV_CMD_DO_JUMP, MAV_FRAME_MISSION, qQNaN(), QGroundControlQmlGlobal::AltitudeFrameRelative},
    };
    PlanMasterController planController(MAV_AUTOPILOT_PX4, QGCMAVLink::vehicleClassToMavType(vehicleClass));
    QGCMAVLink::VehicleClass_t commandVehicleClass = vtolMode == QGCMAVLink::VehicleClassGeneric ? vehicleClass : vtolMode;
    std::unique_ptr<Vehicle> vehicle(new Vehicle(MAV_AUTOPILOT_PX4, QGCMAVLink::vehicleClassToMavType(vehicleClass)));
    for (size_t testIdx = 0; testIdx < sizeof(testCases) / sizeof(testCases[0]); testIdx++) {
        auto& testCase = testCases[testIdx];
        auto* missionCommandTree = MissionCommandTree::instance();
        const MissionCommandUIInfo* uiInfo = missionCommandTree->getUIInfo(vehicle.get(), commandVehicleClass, testCase.command);
        TEST_DEBUG(QStringLiteral("Command %1").arg(missionCommandTree->rawName(testCase.command)));
        typedef QPair<int, QString> FactInfoPair_t;
        QList<FactInfoPair_t> cExpectedTextFieldInfo;
        QList<FactInfoPair_t> cExpectedComboBoxInfo;
        QList<FactInfoPair_t> cExpectedNaNFieldInfo;
        QList<FactInfoPair_t> cExpectedAdvancedTextFieldInfo;
        QList<FactInfoPair_t> cExpectedAdvancedComboBoxInfo;
        QList<FactInfoPair_t> cExpectedAdvancedNaNFieldInfo;
        for (int paramIndex = 1; paramIndex <= 7; paramIndex++) {
            bool showUI = false;
            auto paramInfo = uiInfo->getParamInfo(paramIndex, showUI);
            if (paramInfo && showUI) {
                if (paramInfo->advanced()) {
                    if (paramInfo->nanUnchanged()) {
                        cExpectedAdvancedNaNFieldInfo.append(FactInfoPair_t(paramIndex, paramInfo->label()));
                    } else if (paramInfo->enumStrings().count() > 0) {
                        cExpectedAdvancedComboBoxInfo.append(FactInfoPair_t(paramIndex, paramInfo->label()));
                    } else {
                        cExpectedAdvancedTextFieldInfo.append(FactInfoPair_t(paramIndex, paramInfo->label()));
                    }
                } else {
                    if (paramInfo->nanUnchanged()) {
                        cExpectedNaNFieldInfo.append(FactInfoPair_t(paramIndex, paramInfo->label()));
                    } else if (paramInfo->enumStrings().count() > 0) {
                        cExpectedComboBoxInfo.append(FactInfoPair_t(paramIndex, paramInfo->label()));
                    } else {
                        cExpectedTextFieldInfo.append(FactInfoPair_t(paramIndex, paramInfo->label()));
                    }
                }
            }
        }
        MissionItem missionItem(
            1,           // sequence number
            testCase.command, testCase.frame,
            10.1234567,  // param 1-7
            20.1234567, 30.1234567, 40.1234567, 50.1234567, 60.1234567, 70.1234567,
            true,        // autoContinue
            false);      // isCurrentItem
        SimpleMissionItem simpleMissionItem(&planController, false /* flyView */, missionItem);
        MissionController::MissionFlightStatus_t missionFlightStatus;
        missionFlightStatus.vtolMode = vtolMode;
        missionFlightStatus.vehicleSpeed = 10;
        missionFlightStatus.gimbalYaw = qQNaN();
        missionFlightStatus.gimbalPitch = qQNaN();
        simpleMissionItem.setMissionFlightStatus(missionFlightStatus);
        QCOMPARE(simpleMissionItem.textFieldFacts()->count(), cExpectedTextFieldInfo.count());
        for (int j = 0; j < simpleMissionItem.textFieldFacts()->count(); j++) {
            Fact* fact = qobject_cast<Fact*>(simpleMissionItem.textFieldFacts()->get(j));
            TEST_DEBUG(QStringLiteral("textFieldFact %1").arg(fact->name()));
            QCOMPARE(fact->name(), cExpectedTextFieldInfo[j].second);
            QCOMPARE(fact->rawValue().toDouble(), (cExpectedTextFieldInfo[j].first * 10.0) + 0.1234567);
        }
        QCOMPARE(simpleMissionItem.comboboxFacts()->count(), cExpectedComboBoxInfo.count());
        for (int j = 0; j < simpleMissionItem.comboboxFacts()->count(); j++) {
            Fact* fact = qobject_cast<Fact*>(simpleMissionItem.comboboxFacts()->get(j));
            TEST_DEBUG(QStringLiteral("comboBoxFact %1").arg(fact->name()));
            QCOMPARE(fact->name(), cExpectedComboBoxInfo[j].second);
            QCOMPARE(fact->rawValue().toDouble(), (cExpectedComboBoxInfo[j].first * 10.0) + 0.1234567);
        }
        QCOMPARE(simpleMissionItem.nanFacts()->count(), cExpectedNaNFieldInfo.count());
        for (int j = 0; j < simpleMissionItem.nanFacts()->count(); j++) {
            Fact* fact = qobject_cast<Fact*>(simpleMissionItem.nanFacts()->get(j));
            TEST_DEBUG(QStringLiteral("nanFieldFact %1").arg(fact->name()));
            QCOMPARE(fact->name(), cExpectedNaNFieldInfo[j].second);
            QCOMPARE(fact->rawValue().toDouble(), qQNaN());
        }
        QCOMPARE(simpleMissionItem.textFieldFactsAdvanced()->count(), cExpectedAdvancedTextFieldInfo.count());
        for (int j = 0; j < simpleMissionItem.textFieldFactsAdvanced()->count(); j++) {
            Fact* fact = qobject_cast<Fact*>(simpleMissionItem.textFieldFactsAdvanced()->get(j));
            TEST_DEBUG(QStringLiteral("advancedTextFieldFact %1").arg(fact->name()));
            QCOMPARE(fact->name(), cExpectedAdvancedTextFieldInfo[j].second);
            QCOMPARE(fact->rawValue().toDouble(), (cExpectedAdvancedTextFieldInfo[j].first * 10.0) + 0.1234567);
        }
        QCOMPARE(simpleMissionItem.comboboxFactsAdvanced()->count(), cExpectedAdvancedComboBoxInfo.count());
        for (int j = 0; j < simpleMissionItem.comboboxFactsAdvanced()->count(); j++) {
            Fact* fact = qobject_cast<Fact*>(simpleMissionItem.comboboxFactsAdvanced()->get(j));
            TEST_DEBUG(QStringLiteral("advancedComboBoxFact %1").arg(fact->name()));
            QCOMPARE(fact->name(), cExpectedAdvancedComboBoxInfo[j].second);
            QCOMPARE(fact->rawValue().toDouble(), (cExpectedAdvancedComboBoxInfo[j].first * 10.0) + 0.1234567);
        }
        QCOMPARE(simpleMissionItem.nanFactsAdvanced()->count(), cExpectedAdvancedNaNFieldInfo.count());
        for (int j = 0; j < simpleMissionItem.nanFactsAdvanced()->count(); j++) {
            Fact* fact = qobject_cast<Fact*>(simpleMissionItem.nanFactsAdvanced()->get(j));
            TEST_DEBUG(QStringLiteral("advancedNaNFieldFact %1").arg(fact->name()));
            QCOMPARE(fact->name(), cExpectedAdvancedNaNFieldInfo[j].second);
            QCOMPARE(fact->rawValue().toDouble(), (cExpectedAdvancedNaNFieldInfo[j].first * 10.0) + 0.1234567);
        }
        if (!qIsNaN(testCase.altValue)) {
            QCOMPARE(simpleMissionItem.altitudeFrame(), testCase.altFrame);
            QCOMPARE(simpleMissionItem.altitude()->rawValue().toDouble(), testCase.altValue);
        }
    }
}

void SimpleMissionItemTest::_testEditorFacts()
{
    _testEditorFactsWorker(QGCMAVLink::VehicleClassMultiRotor, QGCMAVLink::VehicleClassGeneric);
    _testEditorFactsWorker(QGCMAVLink::VehicleClassFixedWing, QGCMAVLink::VehicleClassGeneric);
    _testEditorFactsWorker(QGCMAVLink::VehicleClassVTOL, QGCMAVLink::VehicleClassMultiRotor);
    _testEditorFactsWorker(QGCMAVLink::VehicleClassVTOL, QGCMAVLink::VehicleClassFixedWing);
}

void SimpleMissionItemTest::_testDefaultValues()
{
    SimpleMissionItem item(planController(), false /* flyView */, false /* forLoad */);
    item.missionItem().setCommand(MAV_CMD_NAV_WAYPOINT);
    item.missionItem().setFrame(MAV_FRAME_GLOBAL_RELATIVE_ALT);
    QCOMPARE(item.missionItem().param7(), SettingsManager::instance()->appSettings()->defaultMissionItemAltitude()->rawValue().toDouble());
}

void SimpleMissionItemTest::_testCommandChangeCoordinateCarryOver_data()
{
    QTest::addColumn<int>("fromCommand");
    QTest::addColumn<double>("param5");
    QTest::addColumn<double>("param6");
    QTest::addColumn<int>("toCommand");
    QTest::addColumn<bool>("viaCommandFact");
    QTest::addColumn<bool>("expectHint");

    const int waypoint = MAV_CMD_NAV_WAYPOINT;
    const int setActuator = MAV_CMD_DO_SET_ACTUATOR;

    // 0 is the command of a newly created item, which is given its coordinate before its command
    QTest::addRow("newItemKeepsCoordinate") << 0 << 10.0 << 20.0 << waypoint << false << false;
    QTest::addRow("coordinateCommandKeepsCoordinate") << waypoint << 10.0 << 20.0 << static_cast<int>(MAV_CMD_NAV_LOITER_TIME) << false << false;
    QTest::addRow("setActuatorUnsetUsesHint") << setActuator << qQNaN() << qQNaN() << waypoint << false << true;
    QTest::addRow("setActuatorEnteredUsesHint") << setActuator << 0.5 << -0.25 << waypoint << false << true;
    // The raw edit command selector writes the command Fact directly
    QTest::addRow("setActuatorUnsetUsesHintViaCommandFact") << setActuator << qQNaN() << qQNaN() << waypoint << true << true;
    QTest::addRow("setActuatorEnteredUsesHintViaCommandFact") << setActuator << 0.5 << -0.25 << waypoint << true << true;
}

void SimpleMissionItemTest::_testCommandChangeCoordinateCarryOver()
{
    QFETCH(int, fromCommand);
    QFETCH(double, param5);
    QFETCH(double, param6);
    QFETCH(int, toCommand);
    QFETCH(bool, viaCommandFact);
    QFETCH(bool, expectHint);

    const QGeoCoordinate mapCenterHint(47.3769, 8.549444);
    SimpleMissionItem item(planController(), false /* flyView */, false /* forLoad */);
    item.setCommand(fromCommand);
    item.missionItem().setParam5(param5);
    item.missionItem().setParam6(param6);
    item.setMapCenterHintForCommandChange(mapCenterHint);

    if (viaCommandFact) {
        item.missionItem().setCommand(static_cast<MAV_CMD>(toCommand));
    } else {
        item.setCommand(toCommand);
    }

    QVERIFY(item.specifiesCoordinate());
    QCOMPARE(item.coordinate().latitude(), expectHint ? mapCenterHint.latitude() : param5);
    QCOMPARE(item.coordinate().longitude(), expectHint ? mapCenterHint.longitude() : param6);
}

void SimpleMissionItemTest::_additionalTimeDelayIsHoldTime_data()
{
    QTest::addColumn<int>("command");
    QTest::addColumn<bool>("holds");

    QTest::newRow("waypoint") << static_cast<int>(MAV_CMD_NAV_WAYPOINT) << true;
    QTest::newRow("splineWaypoint") << static_cast<int>(MAV_CMD_NAV_SPLINE_WAYPOINT) << true;
    QTest::newRow("loiterTime") << static_cast<int>(MAV_CMD_NAV_LOITER_TIME) << true;
    QTest::newRow("navDelay") << static_cast<int>(MAV_CMD_NAV_DELAY) << true;
    QTest::newRow("conditionDelay") << static_cast<int>(MAV_CMD_CONDITION_DELAY) << true;
    // param1 is the number of turns, which counts as distance
    QTest::newRow("loiterTurns") << static_cast<int>(MAV_CMD_NAV_LOITER_TURNS) << false;
}

void SimpleMissionItemTest::_additionalTimeDelayIsHoldTime()
{
    QFETCH(int, command);
    QFETCH(bool, holds);

    SimpleMissionItem item(planController(), false /* flyView */, false /* forLoad */);
    item.setCommand(command);
    QSignalSpy delaySpy(&item, &VisualMissionItem::additionalTimeDelayChanged);
    item.missionItem().setParam1(300.0);

    QCOMPARE(item.additionalTimeDelay(), holds ? 300.0 : 0.0);
    QCOMPARE(delaySpy.count(), holds ? 1 : 0);
}

void SimpleMissionItemTest::_loiterRadiusShownWhenEditable_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<MAV_TYPE>("vehicleType");
    QTest::addColumn<int>("command");
    QTest::addColumn<bool>("multicopterMode");
    QTest::addColumn<bool>("shown");

    // mavlink/qgroundcontrol#4204
    QTest::newRow("ArduCopter loiterTurns") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_TURNS) << false << true;
    QTest::newRow("ArduCopter loiterTime") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_TIME) << false << false;
    QTest::newRow("ArduCopter loiterUnlim") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_UNLIM) << false << false;
    QTest::newRow("Betaflight loiterTurns") << MAV_AUTOPILOT_BETAFLIGHT << MAV_TYPE_QUADROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_TURNS) << false << false;
    QTest::newRow("Betaflight fixedWing loiterTurns") << MAV_AUTOPILOT_BETAFLIGHT << MAV_TYPE_FIXED_WING << static_cast<int>(MAV_CMD_NAV_LOITER_TURNS) << false << false;
    QTest::newRow("PX4 multirotor loiterTime") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_TIME) << false << false;
    QTest::newRow("ArduPlane loiterTime") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_FIXED_WING << static_cast<int>(MAV_CMD_NAV_LOITER_TIME) << false << false;
    QTest::newRow("PX4 fixedWing loiterTime") << MAV_AUTOPILOT_PX4 << MAV_TYPE_FIXED_WING << static_cast<int>(MAV_CMD_NAV_LOITER_TIME) << false << true;
    // MC: after a transition to multicopter. ArduPlane still flies LOITER_TURNS as a fixed-wing loiter.
    QTest::newRow("QuadPlane MC loiterTurns") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_VTOL_FIXEDROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_TURNS) << true << true;
    QTest::newRow("QuadPlane MC loiterUnlim") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_VTOL_FIXEDROTOR << static_cast<int>(MAV_CMD_NAV_LOITER_UNLIM) << true << false;
    QTest::newRow("PX4 fixedWing loiterToAlt") << MAV_AUTOPILOT_PX4 << MAV_TYPE_FIXED_WING << static_cast<int>(MAV_CMD_NAV_LOITER_TO_ALT) << false << true;
}

void SimpleMissionItemTest::_loiterRadiusShownWhenEditable()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(MAV_TYPE, vehicleType);
    QFETCH(int, command);
    QFETCH(bool, multicopterMode);
    QFETCH(bool, shown);

    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    if ((autopilot == MAV_AUTOPILOT_BETAFLIGHT) && !betaflightFirmwareSupported()) {
        QSKIP("Betaflight support not registered in this build");
    }

    PlanMasterController controller(autopilot, vehicleType);
    SimpleMissionItem item(&controller, false /* flyView */, false /* forLoad */);
    item.setCommand(command);
    if (multicopterMode) {
        MissionFlightStatus_t flightStatus{};
        flightStatus.vtolMode = QGCMAVLink::VehicleClassMultiRotor;
        flightStatus.gimbalYaw = qQNaN();
        flightStatus.gimbalPitch = qQNaN();
        QSignalSpy showLoiterRadiusSpy(&item, &SimpleMissionItem::showLoiterRadiusChanged);
        item.setMissionFlightStatus(flightStatus);
        QCOMPARE(showLoiterRadiusSpy.count(), 1);
    }

    QCOMPARE(item.showLoiterRadius(), shown);
}

void SimpleMissionItemTest::_testSignals()
{
    MissionItem& missionItem = _simpleItem->missionItem();
    // Check that changing to the same coordinate does not signal
    _simpleItem->setCoordinate(QGeoCoordinate(missionItem.param5(), missionItem.param6(), missionItem.param7()));
    QVERIFY(_spyVisualItem->noneEmitted());
    QVERIFY(_spySimpleItem->noneEmitted());
    // Check coordinateChanged signalling. Calling setCoordinate should trigger:
    //      coordinateChanged, exitCoordinateChanged, dirtyChanged
    //      amslEntryAltChanged, amslExitAltChanged, terrainAltitudeChanged (altitude depends on position)
    // Check that actually changing coordinate signals correctly
    _simpleItem->setCoordinate(QGeoCoordinate(missionItem.param5() + 1, missionItem.param6(), missionItem.param7()));
    QVERIFY(_spyVisualItem->onlyEmittedOnce(
        "coordinateChanged", "entryCoordinateChanged", "exitCoordinateChanged", "dirtyChanged", "amslEntryAltChanged", "amslExitAltChanged", "terrainAltitudeChanged"));
    _spyVisualItem->clearAllSignals();
    _spySimpleItem->clearAllSignals();
    _simpleItem->setCoordinate(QGeoCoordinate(missionItem.param5(), missionItem.param6() + 1, missionItem.param7()));
    QVERIFY(_spyVisualItem->onlyEmittedOnce(
        "coordinateChanged", "entryCoordinateChanged", "exitCoordinateChanged", "dirtyChanged", "amslEntryAltChanged", "amslExitAltChanged", "terrainAltitudeChanged"));
    _spyVisualItem->clearAllSignals();
    _spySimpleItem->clearAllSignals();
    // Altitude in coordinate is not used in setCoordinate
    _simpleItem->setCoordinate(QGeoCoordinate(missionItem.param5(), missionItem.param6(), missionItem.param7() + 1));
    QVERIFY(_spyVisualItem->noneEmitted());
    QVERIFY(_spySimpleItem->noneEmitted());
    _spyVisualItem->clearAllSignals();
    // Check dirtyChanged signalling
    missionItem.setParam1(missionItem.param1());
    QVERIFY(_spyVisualItem->noneEmitted());
    missionItem.setParam2(missionItem.param2());
    QVERIFY(_spyVisualItem->noneEmitted());
    missionItem.setParam3(missionItem.param3());
    QVERIFY(_spyVisualItem->noneEmitted());
    missionItem.setParam4(missionItem.param4());
    QVERIFY(_spyVisualItem->noneEmitted());
    // Changing params should emit dirtyChanged (may also emit other related signals)
    missionItem.setParam1(missionItem.param1() + 1);
    QVERIFY(_spyVisualItem->emitted("dirtyChanged"));
    _spyVisualItem->clearAllSignals();
    missionItem.setParam2(missionItem.param2() + 1);
    QVERIFY(_spyVisualItem->emitted("dirtyChanged"));
    _spyVisualItem->clearAllSignals();
    missionItem.setParam3(missionItem.param3() + 1);
    QVERIFY(_spyVisualItem->emitted("dirtyChanged"));
    _spyVisualItem->clearAllSignals();
    missionItem.setParam4(missionItem.param4() + 1);
    QVERIFY(_spyVisualItem->emitted("dirtyChanged"));
    _spyVisualItem->clearAllSignals();
    // Changing altitude frame should emit these signals (may also emit other related signals)
    _simpleItem->setAltitudeFrame(_simpleItem->altitudeFrame() == QGroundControlQmlGlobal::AltitudeFrameRelative ? QGroundControlQmlGlobal::AltitudeFrameAbsolute
                                                                                                                 : QGroundControlQmlGlobal::AltitudeFrameRelative);
    QVERIFY(_spySimpleItem->emitted("dirtyChanged", "friendlyEditAllowedChanged", "altitudeFrameChanged"));
    _spySimpleItem->clearAllSignals();
    _spyVisualItem->clearAllSignals();
    // Check commandChanged signalling. Call setCommand should trigger:
    //      commandChanged
    //      commandNameChanged
    //      dirtyChanged
    //      coordinateChanged - since altitude will be set back to default
    _simpleItem->setCommand(MAV_CMD_NAV_WAYPOINT);
    QVERIFY(_spyVisualItem->noneEmitted());
    QVERIFY(_spySimpleItem->noneEmitted());
    _simpleItem->setCommand(MAV_CMD_NAV_LOITER_TIME);
    QVERIFY(_spySimpleItem->emitted("commandChanged"));
    QVERIFY(_spyVisualItem->emitted("commandNameChanged", "dirtyChanged"));
}

void SimpleMissionItemTest::_testCameraSectionDirty()
{
    CameraSection* cameraSection = _simpleItem->cameraSection();
    QVERIFY(!cameraSection->dirty());
    QVERIFY(!_simpleItem->dirty());
    // Dirtying the camera section should also dirty the item
    cameraSection->setDirty(true);
    QVERIFY(_simpleItem->dirty());
    // Clearing the dirty bit from the item should also clear the dirty bit on the camera section
    _simpleItem->setDirty(false);
    QVERIFY(!cameraSection->dirty());
}

void SimpleMissionItemTest::_testSpeedSectionDirty()
{
    SpeedSection* speedSection = _simpleItem->speedSection();
    QVERIFY(!speedSection->dirty());
    QVERIFY(!_simpleItem->dirty());
    // Dirtying the speed section should also dirty the item
    speedSection->setDirty(true);
    QVERIFY(_simpleItem->dirty());
    // Clearing the dirty bit from the item should also clear the dirty bit on the camera section
    _simpleItem->setDirty(false);
    QVERIFY(!speedSection->dirty());
}

void SimpleMissionItemTest::_testCameraSection()
{
    // No gimbal yaw to start with
    QVERIFY(qIsNaN(_simpleItem->specifiedGimbalYaw()));
    QVERIFY(qIsNaN(_simpleItem->missionGimbalYaw()));
    QCOMPARE(_simpleItem->dirty(), false);
    double gimbalYaw = 10.1234;
    _simpleItem->cameraSection()->setSpecifyGimbal(true);
    _simpleItem->cameraSection()->gimbalYaw()->setRawValue(gimbalYaw);
    QCOMPARE(_simpleItem->specifiedGimbalYaw(), gimbalYaw);
    QVERIFY(qIsNaN(_simpleItem->missionGimbalYaw()));
    QVERIFY(_spyVisualItem->emitted("specifiedGimbalYawChanged"));
    QCOMPARE(_simpleItem->dirty(), true);
}

void SimpleMissionItemTest::_testSpeedSection()
{
    // No flight speed
    QVERIFY(qIsNaN(_simpleItem->specifiedFlightSpeed()));
    QCOMPARE(_simpleItem->dirty(), false);
    double flightSpeed = 10.1234;
    _simpleItem->speedSection()->setSpecifyFlightSpeed(true);
    _simpleItem->speedSection()->flightSpeed()->setRawValue(flightSpeed);
    QCOMPARE(_simpleItem->specifiedFlightSpeed(), flightSpeed);
    QVERIFY(_spyVisualItem->emitted("specifiedFlightSpeedChanged"));
    QCOMPARE(_simpleItem->dirty(), true);
}

void SimpleMissionItemTest::_testAltitudePropogation()
{
    // Make sure that changes to altitude propogate to param 7 of the mission item
    _simpleItem->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameRelative);
    _simpleItem->altitude()->setRawValue(_simpleItem->altitude()->rawValue().toDouble() + 1);
    QCOMPARE(_simpleItem->altitude()->rawValue().toDouble(), _simpleItem->missionItem().param7());
    QCOMPARE(_simpleItem->missionItem().frame(), MAV_FRAME_GLOBAL_RELATIVE_ALT);
    _simpleItem->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
    _simpleItem->altitude()->setRawValue(_simpleItem->altitude()->rawValue().toDouble() + 1);
    QCOMPARE(_simpleItem->altitude()->rawValue().toDouble(), _simpleItem->missionItem().param7());
    QCOMPARE(_simpleItem->missionItem().frame(), MAV_FRAME_GLOBAL);
}

void SimpleMissionItemTest::_testCalcAboveTerrainSaveLoad()
{
    // Regression test for https://github.com/mavlink/qgroundcontrol/issues/13513
    // When saving/loading a mission with CalcAboveTerrain altitude mode, the AMSL altitude
    // must be preserved correctly rather than being overwritten with the above-terrain value.

    const double terrainAlt = 500.0;       // Terrain elevation at the waypoint
    const double aboveTerrainAlt = 250.0;  // User-specified height above terrain
    const double amslAlt = terrainAlt + aboveTerrainAlt;

    // Setup the item with CalcAboveTerrain mode and simulate terrain calculation having completed
    _simpleItem->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    _simpleItem->altitude()->setRawValue(aboveTerrainAlt);
    _simpleItem->amslAltAboveTerrain()->setRawValue(amslAlt);
    // For CalcAboveTerrain, param7 should be the AMSL altitude
    _simpleItem->missionItem().setParam7(amslAlt);

    // Save
    QJsonArray missionItems;
    _simpleItem->save(missionItems);
    QVERIFY(missionItems.count() > 0);
    QJsonObject savedJson = missionItems[0].toObject();

    // Verify saved JSON contains the correct altitude data
    QVERIFY(savedJson.contains("AltitudeMode"));
    QVERIFY(savedJson.contains("Altitude"));
    QVERIFY(savedJson.contains("AMSLAltAboveTerrain"));
    QCOMPARE(savedJson["AltitudeMode"].toInt(), static_cast<int>(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain));
    QCOMPARE(savedJson["Altitude"].toDouble(), aboveTerrainAlt);
    QCOMPARE(savedJson["AMSLAltAboveTerrain"].toDouble(), amslAlt);

    // Load into a new SimpleMissionItem (forLoad=true matches production MissionController behavior)
    QString errorString;
    SimpleMissionItem loadedItem(planController(), false /* flyView */, true /* forLoad */);
    QVERIFY(loadedItem.load(savedJson, 1, errorString));

    // Verify state immediately after load — before any terrain query
    QCOMPARE(loadedItem.altitudeFrame(), QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    QCOMPARE(loadedItem.altitude()->rawValue().toDouble(), aboveTerrainAlt);
    QCOMPARE(loadedItem.amslAltAboveTerrain()->rawValue().toDouble(), amslAlt);
    QCOMPARE(loadedItem.missionItem().frame(), MAV_FRAME_GLOBAL);
    QCOMPARE(loadedItem.missionItem().param7(), amslAlt);
}

void SimpleMissionItemTest::_testTerrainDependentLoadQueriesTerrain_data()
{
    QTest::addColumn<int>("altitudeFrame");
    QTest::addColumn<int>("mavFrame");
    QTest::addColumn<QJsonValue>("savedParam7");

    const double aboveTerrainAlt = 40.0;
    QTest::newRow("CalcAboveTerrain without AMSL") << static_cast<int>(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain) << static_cast<int>(MAV_FRAME_GLOBAL)
                                                   << QJsonValue(QJsonValue::Null);
    QTest::newRow("Terrain frame") << static_cast<int>(QGroundControlQmlGlobal::AltitudeFrameTerrain) << static_cast<int>(MAV_FRAME_GLOBAL_TERRAIN_ALT)
                                   << QJsonValue(aboveTerrainAlt);
}

void SimpleMissionItemTest::_testTerrainDependentLoadQueriesTerrain()
{
    QFETCH(int, altitudeFrame);
    QFETCH(int, mavFrame);
    QFETCH(QJsonValue, savedParam7);

    const QGeoCoordinate terrainCoord = UnitTestTerrainData::flat10Region.center();
    const double aboveTerrainAlt = 40.0;
    const double expectedAmslAlt = UnitTestTerrainData::Flat10Region::amslElevation + aboveTerrainAlt;

    const QJsonObject json{
        {"AMSLAltAboveTerrain", QJsonValue::Null},
        {"Altitude", aboveTerrainAlt},
        {"AltitudeMode", altitudeFrame},
        {"autoContinue", true},
        {"command", static_cast<int>(MAV_CMD_NAV_WAYPOINT)},
        {"doJumpId", 1},
        {"frame", mavFrame},
        {"params", QJsonArray{0, 0, 0, QJsonValue::Null, terrainCoord.latitude(), terrainCoord.longitude(), savedParam7}},
        {"type", "SimpleItem"},
    };

    QString errorString;
    SimpleMissionItem loadedItem(planController(), false /* flyView */, true /* forLoad */);
    QVERIFY2(loadedItem.load(json, 1, errorString), qPrintable(errorString));

    QTRY_COMPARE_WITH_TIMEOUT(loadedItem.amslEntryAlt(), expectedAmslAlt, TestTimeout::mediumMs());
    QCOMPARE(loadedItem.readyForSaveState(), VisualMissionItem::ReadyForSave);
    QCOMPARE(loadedItem.amslAltAboveTerrain()->rawValue().toDouble(), expectedAmslAlt);
}

void SimpleMissionItemTest::_testFlyViewTerrainQuery()
{
    // Regression test for VisualMissionItem::terrainAltitudeRequiredInFlyView: FlyView items
    // normally skip terrain queries, but terrain-frame items need terrain altitude to compute
    // their AMSL altitude (used by the 3D view and altitude displays).

    const QGeoCoordinate terrainCoord = UnitTestTerrainData::flat10Region.center();
    const double aboveTerrainAlt = 40.0;

    // Items are constructed at (0,0); the terrain query is triggered by the coordinate change
    // below, mirroring the FlyView mission download flow. The relative item is nudged first so
    // that a wrongly issued query for it would have resolved by the time the terrain item's does.
    MissionItem relativeMissionItem(1, MAV_CMD_NAV_WAYPOINT, MAV_FRAME_GLOBAL_RELATIVE_ALT, 0, 0, 0, 0, 0, 0, aboveTerrainAlt,
                                    true,    // autoContinue
                                    false);  // isCurrentItem
    SimpleMissionItem* relativeItem = new SimpleMissionItem(planController(), true /* flyView */, relativeMissionItem);
    relativeItem->setCoordinate(terrainCoord);

    MissionItem terrainMissionItem(2, MAV_CMD_NAV_WAYPOINT, MAV_FRAME_GLOBAL_TERRAIN_ALT, 0, 0, 0, 0, 0, 0, aboveTerrainAlt,
                                   true,    // autoContinue
                                   false);  // isCurrentItem
    SimpleMissionItem* terrainItem = new SimpleMissionItem(planController(), true /* flyView */, terrainMissionItem);
    terrainItem->setCoordinate(terrainCoord);

    QTRY_COMPARE_WITH_TIMEOUT(terrainItem->terrainAltitude(), UnitTestTerrainData::Flat10Region::amslElevation, TestTimeout::mediumMs());
    QCOMPARE(terrainItem->amslEntryAlt(), UnitTestTerrainData::Flat10Region::amslElevation + aboveTerrainAlt);

    // Non-terrain FlyView items must not have queried
    QVERIFY(qIsNaN(relativeItem->terrainAltitude()));
}

UT_REGISTER_TEST(SimpleMissionItemTest)
