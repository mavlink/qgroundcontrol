#include "BetaflightFirmwarePluginTest.h"

#include <QtCore/QRegularExpression>
#include <QtPositioning/QGeoCoordinate>
#include <QtTest/QTest>

#include "BetaflightFirmwarePlugin.h"
#include "Fact.h"
#include "FirmwarePluginManager.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(BetaflightFirmwarePluginTest, TestLabel::Integration, TestLabel::Vehicle)

void BetaflightFirmwarePluginTest::init()
{
    VehicleTestBetaflight::init();
    if (mockLink()) {
        mockLink()->clearReceivedMavCommandCounts();
    }
}

void BetaflightFirmwarePluginTest::_flushCommandQueue()
{
    vehicle()->sendMavCommand(vehicle()->defaultComponentId(), MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED, false);
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MockLink::MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED) == 1, TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_setParameter(const QString& name, int value)
{
    ParameterManager* paramMgr = vehicle()->parameterManager();
    QVERIFY(paramMgr->parameterExists(ParameterManager::defaultComponentId, name));
    paramMgr->getParameter(ParameterManager::defaultComponentId, name)->setRawValue(value);
    QVERIFY_TRUE_WAIT(paramMgr->pendingWrites(), TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(!paramMgr->pendingWrites(), TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_verifyReposition(const QGeoCoordinate& coordinate, double amslAltitude)
{
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_DO_REPOSITION) == 1, TestTimeout::mediumMs());

    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_COMMAND_INT, message));
    mavlink_command_int_t command{};
    mavlink_msg_command_int_decode(&message, &command);
    QCOMPARE(command.command, static_cast<uint16_t>(MAV_CMD_DO_REPOSITION));
    QCOMPARE(command.frame, static_cast<uint8_t>(MAV_FRAME_GLOBAL));
    QCOMPARE(command.param1, -1.0f);
    QCOMPARE(command.param2, static_cast<float>(MAV_DO_REPOSITION_FLAGS_CHANGE_MODE));
    QCOMPARE_FUZZY(command.x / 1e7, coordinate.latitude(), 1e-6);
    QCOMPARE_FUZZY(command.y / 1e7, coordinate.longitude(), 1e-6);
    QCOMPARE_FUZZY(static_cast<double>(command.z), amslAltitude, 0.5);
}

BetaflightFirmwarePlugin* BetaflightFirmwarePluginTest::_plugin() const
{
    return qobject_cast<BetaflightFirmwarePlugin*>(vehicle()->firmwarePlugin());
}

void BetaflightFirmwarePluginTest::_pluginSelectedForBetaflight()
{
    QVERIFY(qobject_cast<BetaflightFirmwarePlugin*>(vehicle()->firmwarePlugin()));
    QCOMPARE(vehicle()->firmwareTypeString(), QStringLiteral("Betaflight"));
}

void BetaflightFirmwarePluginTest::_flightModesUseBetaflightNames()
{
    const QStringList expected = {
        QStringLiteral("Acro"),      QStringLiteral("Angle"), QStringLiteral("Horizon"), QStringLiteral("Alt Hold"), QStringLiteral("Pos Hold"),
        QStringLiteral("Autopilot"), QStringLiteral("RTL"),   QStringLiteral("Guided"),  QStringLiteral("Land"),     QStringLiteral("Hold"),
    };
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightModes(), expected, TestTimeout::mediumMs());
    QCOMPARE(vehicle()->flightMode(), QStringLiteral("Angle"));
}

void BetaflightFirmwarePluginTest::_setFlightModeSendsCustomMode()
{
    vehicle()->setFlightMode(QStringLiteral("Pos Hold"));
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), QStringLiteral("Pos Hold"), TestTimeout::mediumMs());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_MODE), 1);
}

void BetaflightFirmwarePluginTest::_startMissionOnGroundSendsMissionStartWithoutArming()
{
    QVERIFY(!vehicle()->armed());
    vehicle()->startMission();

    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_MISSION_START) == 1, TestTimeout::mediumMs());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_COMPONENT_ARM_DISARM), 0);
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_SET_MODE), 0);
}

void BetaflightFirmwarePluginTest::_startMissionWhileFlyingSwitchesToAutopilot()
{
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to connect to pressure backend")));
    ignoreLogMessage("Utilities.QGCSensors", QtWarningMsg, QRegularExpression(QStringLiteral("Error Initializing Pressure Sensor")));
    QVERIFY_TRUE_WAIT(!qIsNaN(vehicle()->altitudeAMSL()->rawValue().toDouble()), TestTimeout::mediumMs());
    vehicle()->guidedModeTakeoff(10.0);
    QVERIFY_TRUE_WAIT(vehicle()->underway(), TestTimeout::mediumMs());

    vehicle()->startMission();

    QCOMPARE(vehicle()->flightMode(), QStringLiteral("Autopilot"));
    _flushCommandQueue();
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_MISSION_START), 0);
}

void BetaflightFirmwarePluginTest::_takeoffSendsAmslAltitudeWithoutArming()
{
    QVERIFY_TRUE_WAIT(!qIsNaN(vehicle()->altitudeAMSL()->rawValue().toDouble()), TestTimeout::mediumMs());
    const double altitudeAMSL = vehicle()->altitudeAMSL()->rawValue().toDouble();

    QVERIFY(!vehicle()->armed());
    vehicle()->guidedModeTakeoff(10.0);

    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_NAV_TAKEOFF) == 1, TestTimeout::mediumMs());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_COMPONENT_ARM_DISARM), 0);

    mavlink_message_t message;
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_COMMAND_LONG, message));
    mavlink_command_long_t takeoff;
    mavlink_msg_command_long_decode(&message, &takeoff);
    QCOMPARE(takeoff.command, static_cast<uint16_t>(MAV_CMD_NAV_TAKEOFF));
    QCOMPARE_FUZZY(static_cast<double>(takeoff.param7), altitudeAMSL + 10.0, 0.5);
}

void BetaflightFirmwarePluginTest::_parameterMetaDataLoaded()
{
    ParameterManager* paramMgr = vehicle()->parameterManager();
    Fact* action = paramMgr->getParameter(ParameterManager::defaultComponentId, QStringLiteral("GCS_FS_ACTION"));
    QVERIFY(action->enumStrings().contains(QStringLiteral("AUTO-LAND")));
    Fact* landRate = paramMgr->getParameter(ParameterManager::defaultComponentId, QStringLiteral("AP_LAND_RATE"));
    QCOMPARE(landRate->rawUnits(), QStringLiteral("cm/s"));
}

void BetaflightFirmwarePluginTest::_parameterChangeIsSaved()
{
    _setParameter(QStringLiteral("AP_LAND_RATE"), 30);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_PREFLIGHT_STORAGE) == 1, TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_parameterChangeWhileArmedIsSavedOnDisarm()
{
    mockLink()->setArmed(true);
    QVERIFY_TRUE_WAIT(vehicle()->armed(), TestTimeout::mediumMs());

    _setParameter(QStringLiteral("AP_LAND_RATE"), 30);
    if (QTest::currentTestFailed()) {
        return;
    }
    _flushCommandQueue();
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_PREFLIGHT_STORAGE), 0);

    mockLink()->setArmed(false);
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_PREFLIGHT_STORAGE) == 1, TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_parameterChangesDuringSaveAreSaved()
{
    ParameterManager* const paramMgr = vehicle()->parameterManager();
    paramMgr->setPendingWritesForTest(true);
    paramMgr->setPendingWritesForTest(false);
    paramMgr->setPendingWritesForTest(true);
    paramMgr->setPendingWritesForTest(false);

    QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedMavCommandCount(MAV_CMD_PREFLIGHT_STORAGE), 2, TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_failedParameterSaveIsRetriedAfterDisarm()
{
    mockLink()->setStorageCommandNoAck(true);
    _setParameter(QStringLiteral("AP_LAND_RATE"), 30);
    if (QTest::currentTestFailed()) {
        return;
    }
    QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedMavCommandCount(MAV_CMD_PREFLIGHT_STORAGE), 1, TestTimeout::mediumMs());

    expectAppMessage(QRegularExpression(QStringLiteral("Unable to save Betaflight parameters")));
    mockLink()->sendUnexpectedCommandAck(MAV_CMD_PREFLIGHT_STORAGE, MAV_RESULT_TEMPORARILY_REJECTED);
    mockLink()->setArmed(true);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->armed(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();

    mockLink()->setStorageCommandNoAck(false);
    mockLink()->setArmed(false);
    QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedMavCommandCount(MAV_CMD_PREFLIGHT_STORAGE), 2, TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_actionFlightModes()
{
    const BetaflightFirmwarePlugin* const plugin = _plugin();
    QVERIFY(plugin);
    QCOMPARE(plugin->missionFlightMode(), QStringLiteral("Autopilot"));
    QCOMPARE(plugin->rtlFlightMode(), QStringLiteral("RTL"));
    QCOMPARE(plugin->landFlightMode(), QStringLiteral("Land"));
    QCOMPARE(plugin->takeOffFlightMode(), QStringLiteral("Takeoff"));
    QCOMPARE(plugin->pauseFlightMode(), QStringLiteral("Hold"));
    QCOMPARE(plugin->gotoFlightMode(), QStringLiteral("Guided"));
    QCOMPARE(plugin->stabilizedFlightMode(), QStringLiteral("Angle"));
    QCOMPARE(plugin->takeControlFlightMode(), QStringLiteral("Pos Hold"));
}

void BetaflightFirmwarePluginTest::_setUnknownFlightModeFails()
{
    uint8_t baseMode = 0;
    uint32_t customMode = 0;
    expectLogMessage("FirmwarePlugin.BetaflightFirmwarePlugin", QtWarningMsg, QRegularExpression(QStringLiteral("Unknown flight mode")));
    QVERIFY(!_plugin()->setFlightMode(QStringLiteral("Not A Mode"), &baseMode, &customMode));
    verifyExpectedLogMessage();
}

void BetaflightFirmwarePluginTest::_guidedModeFollowsFlightMode()
{
    QVERIFY(!vehicle()->flightMode().isEmpty());
    QVERIFY(!_plugin()->isGuidedMode(vehicle()));

    vehicle()->setGuidedMode(true);
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), QStringLiteral("Guided"), TestTimeout::mediumMs());
    QVERIFY(_plugin()->isGuidedMode(vehicle()));

    vehicle()->setFlightMode(QStringLiteral("Hold"));
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), QStringLiteral("Hold"), TestTimeout::mediumMs());
    QVERIFY(_plugin()->isGuidedMode(vehicle()));
}

void BetaflightFirmwarePluginTest::_pauseSendsPauseContinue()
{
    vehicle()->pauseVehicle();
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_DO_PAUSE_CONTINUE) == 1, TestTimeout::mediumMs());

    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_COMMAND_LONG, message));
    mavlink_command_long_t command{};
    mavlink_msg_command_long_decode(&message, &command);
    QCOMPARE(command.command, static_cast<uint16_t>(MAV_CMD_DO_PAUSE_CONTINUE));
    QCOMPARE(command.param1, 0.0f);
}

void BetaflightFirmwarePluginTest::_rtlAndLandSetFlightMode()
{
    vehicle()->guidedModeRTL(false);
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), QStringLiteral("RTL"), TestTimeout::mediumMs());

    vehicle()->guidedModeLand();
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->flightMode(), QStringLiteral("Land"), TestTimeout::mediumMs());
}

void BetaflightFirmwarePluginTest::_gotoSendsRepositionAtVehicleAltitude()
{
    QVERIFY_TRUE_WAIT(vehicle()->coordinate().isValid(), TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(!qIsNaN(vehicle()->altitudeAMSL()->rawValue().toDouble()), TestTimeout::mediumMs());
    const double altitudeAMSL = vehicle()->altitudeAMSL()->rawValue().toDouble();
    const QGeoCoordinate target = vehicle()->coordinate().atDistanceAndAzimuth(50, 45);

    QVERIFY(vehicle()->guidedModeGotoLocation(target));
    _verifyReposition(target, altitudeAMSL);
}

void BetaflightFirmwarePluginTest::_changeAltitudeSendsRepositionAtCurrentPosition()
{
    QVERIFY_TRUE_WAIT(vehicle()->coordinate().isValid(), TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(!qIsNaN(vehicle()->altitudeAMSL()->rawValue().toDouble()), TestTimeout::mediumMs());
    const double altitudeAMSL = vehicle()->altitudeAMSL()->rawValue().toDouble();
    const QGeoCoordinate position = vehicle()->coordinate();

    vehicle()->guidedModeChangeAltitude(5.0, false);
    _verifyReposition(position, altitudeAMSL + 5.0);
}

void BetaflightFirmwarePluginTest::_changeGroundSpeedSendsChangeSpeed()
{
    vehicle()->guidedModeChangeGroundSpeedMetersSecond(3.0);
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavCommandCount(MAV_CMD_DO_CHANGE_SPEED) == 1, TestTimeout::mediumMs());

    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_COMMAND_LONG, message));
    mavlink_command_long_t command{};
    mavlink_msg_command_long_decode(&message, &command);
    QCOMPARE(command.command, static_cast<uint16_t>(MAV_CMD_DO_CHANGE_SPEED));
    QCOMPARE(command.param1, 1.0f);
    QCOMPARE(command.param2, 3.0f);
    QCOMPARE(command.param3, -1.0f);
}

void BetaflightFirmwarePluginTest::_speedLimitComesFromApMaxVel()
{
    QVERIFY(_plugin()->mulirotorSpeedLimitsAvailable(vehicle()));
    QCOMPARE(_plugin()->maximumHorizontalSpeedMultirotorMetersSecond(vehicle()), 5.0);
}

void BetaflightFirmwarePluginTest::_supportedMissionCommands()
{
    const QList<MAV_CMD> commands = _plugin()->supportedMissionCommands(QGCMAVLink::VehicleClassMultiRotor);
    QVERIFY(commands.contains(MAV_CMD_NAV_TAKEOFF));
    QVERIFY(commands.contains(MAV_CMD_NAV_WAYPOINT));
    QVERIFY(commands.contains(MAV_CMD_NAV_LAND));
    QVERIFY(!commands.contains(MAV_CMD_DO_SET_CAM_TRIGG_DIST));
}

void BetaflightFirmwarePluginTest::_supportedVehicleClasses()
{
    const QList<QGCMAVLink::VehicleClass_t> classes = FirmwarePluginManager::instance()->supportedVehicleClasses(QGCMAVLink::FirmwareClassBetaflight);
    QCOMPARE(classes, QList<QGCMAVLink::VehicleClass_t>({QGCMAVLink::VehicleClassMultiRotor, QGCMAVLink::VehicleClassFixedWing}));
}
