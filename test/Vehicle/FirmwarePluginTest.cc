#include "FirmwarePluginTest.h"

#include <memory>

#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtTest/QSignalSpy>

#include "APM.h"
#include "APMAutoPilotPlugin.h"
#include "APMFirmwarePlugin.h"
#include "AppSettings.h"
#include "ArduCopterFirmwarePlugin.h"
#include "ArduPlaneFirmwarePlugin.h"
#include "ArduRoverFirmwarePlugin.h"
#include "ArduSubFirmwarePlugin.h"
#include "BetaflightAutoPilotPlugin.h"
#include "FirmwarePlugin.h"
#include "GenericAutoPilotPlugin.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "PX4AutoPilotPlugin.h"
#include "PX4FirmwarePlugin.h"
#include "QGCMAVLink.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleSupports.h"

void FirmwarePluginTest::_autopilotPlugin_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<const QMetaObject*>("pluginType");

    QTest::newRow("generic") << MAV_AUTOPILOT_GENERIC << &GenericAutoPilotPlugin::staticMetaObject;
    QTest::newRow("px4") << MAV_AUTOPILOT_PX4 << &PX4AutoPilotPlugin::staticMetaObject;
    if (apmFirmwareSupported()) {
        QTest::newRow("ardupilot") << MAV_AUTOPILOT_ARDUPILOTMEGA << &APMAutoPilotPlugin::staticMetaObject;
    }
    if (betaflightFirmwareSupported()) {
        QTest::newRow("betaflight") << MAV_AUTOPILOT_BETAFLIGHT << &BetaflightAutoPilotPlugin::staticMetaObject;
    }
}

void FirmwarePluginTest::_autopilotPlugin()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(const QMetaObject*, pluginType);

    Vehicle vehicle(autopilot, MAV_TYPE_QUADROTOR);
    AutoPilotPlugin* const plugin = vehicle.firmwarePlugin()->autopilotPlugin(&vehicle);
    QVERIFY(plugin);
    QVERIFY2(plugin->metaObject()->inherits(pluginType), plugin->metaObject()->className());
    QCOMPARE(plugin->parent(), &vehicle);
}

void FirmwarePluginTest::_offlineCapabilitiesFollowFirmwareAndVehicleClass()
{
    AppSettings* const settings = SettingsManager::instance()->appSettings();
    settings->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::FirmwareClassGeneric);
    settings->offlineEditingVehicleClass()->setRawValue(QGCMAVLink::VehicleClassRoverBoat);

    Vehicle vehicle(Vehicle::MAV_AUTOPILOT_TRACK, Vehicle::MAV_TYPE_TRACK);
    const VehicleSupports* const supports = vehicle.supports();
    QVERIFY(supports);
    QVERIFY(supports->terrainFrame());
    QVERIFY(!supports->negativeThrust());
    QVERIFY(!supports->setHomeMissionCommand());

    QSignalSpy terrainChanged(supports, &VehicleSupports::terrainFrameChanged);
    settings->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::FirmwareClassPX4);
    QCOMPARE(terrainChanged.count(), 1);
    QVERIFY(!supports->terrainFrame());
    QVERIFY(supports->negativeThrust());
    QVERIFY(supports->setHomeMissionCommand());
    QVERIFY(!supports->guidedTakeoffWithoutAltitude());

    settings->offlineEditingVehicleClass()->setRawValue(QGCMAVLink::VehicleClassFixedWing);
    QVERIFY(!supports->negativeThrust());
    QVERIFY(supports->guidedTakeoffWithoutAltitude());
    QVERIFY(!supports->guidedTakeoffWithAltitude());

    settings->offlineEditingVehicleClass()->setRawValue(QGCMAVLink::VehicleClassMultiRotor);
    QVERIFY(!supports->guidedTakeoffWithoutAltitude());
    QVERIFY(supports->guidedTakeoffWithAltitude());
}

void FirmwarePluginTest::_flightCustomVersion()
{
    const FirmwarePlugin generic;
    constexpr uint8_t fullHash[] = {'a', 'b', 'c', 'd', '1', '2', '3', '4'};
    const auto text = generic.decodeFlightCustomVersion(fullHash);
    QCOMPARE(text.gitHash, QStringLiteral("abcd1234"));
    QVERIFY(text.customVersion.isNull());

    constexpr uint8_t shortHash[] = {'a', 'b', 'c', 0, '1', '2', '3', '4'};
    QCOMPARE(generic.decodeFlightCustomVersion(shortHash).gitHash, QStringLiteral("abc"));

    const PX4FirmwarePlugin px4;
    constexpr uint8_t binaryHash[] = {3, 17, 1, 0x78, 0x56, 0x34, 0x12, 0};
    const auto binary = px4.decodeFlightCustomVersion(binaryHash);
    QCOMPARE(binary.gitHash, QStringLiteral("0012345678011103"));
    QCOMPARE(binary.customVersion, QVersionNumber(1, 17, 3));
}

void FirmwarePluginTest::_missionCurrentCommandSupport()
{
    using Support = FirmwarePluginInstanceData::CommandSupportedResult;
    constexpr MAV_CMD command = MAV_CMD_DO_SET_MISSION_CURRENT;

    PX4FirmwarePluginInstanceData px4;
    px4.setCommandSupported(command, Support::SUPPORTED);
    QCOMPARE(px4.getCommandSupported(command), Support::UNSUPPORTED);

    APMFirmwarePluginInstanceData apm;
    QCOMPARE(apm.anyVersionSupportsCommand(command), Support::SUPPORTED);
    QCOMPARE(apm.getCommandSupported(command), Support::UNKNOWN);
    apm.setCommandSupported(command, Support::SUPPORTED);
    QCOMPARE(apm.getCommandSupported(command), Support::SUPPORTED);
    QCOMPARE(APMFirmwarePluginInstanceData().getCommandSupported(command), Support::UNKNOWN);
}

void FirmwarePluginTest::_stableFirmwareNotifiedOncePerVersion_data()
{
    QTest::addColumn<QString>("latest");
    QTest::addColumn<QString>("seen");
    QTest::addColumn<bool>("expected");

    QTest::newRow("never seen") << "4.6.2" << "" << true;
    QTest::newRow("already seen") << "4.6.2" << "4.6.2" << false;
    QTest::newRow("newer than seen") << "4.6.3" << "4.6.2" << true;
    QTest::newRow("suffixed release") << "4.10.0-beta1" << "4.9.0" << true;
    QTest::newRow("older than seen") << "4.6.1" << "4.6.2" << false;
    QTest::newRow("corrupt setting") << "4.6.2" << "junk" << true;
    QTest::newRow("unparseable latest") << "junk" << "" << false;
    QTest::newRow("unexpected tag prefix") << "v4.6.2" << "" << false;
    QTest::newRow("missing patch") << "4.6" << "" << false;
}

void FirmwarePluginTest::_stableFirmwareNotifiedOncePerVersion()
{
    QFETCH(QString, latest);
    QFETCH(QString, seen);
    QFETCH(bool, expected);

    QCOMPARE(FirmwarePlugin::isStableFirmwareVersionUnseen(latest, seen), expected);
}

void FirmwarePluginTest::_minimumSupportedVersionWarning_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<MAV_TYPE>("vehicleType");
    QTest::addColumn<QVersionNumber>("version");
    QTest::addColumn<QString>("expectedWarning");

    const QVersionNumber notSet;
    const QString unknown = QStringLiteral("Unable to determine the firmware version");
    const QString unsupported = QStringLiteral("running firmware version %1\\. Versions older than .* %2 are unsupported");

    QTest::newRow("px4 below") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << QVersionNumber(1, 13, 3) << unsupported.arg("1.13.3", "1.14.0");
    QTest::newRow("px4 minimum") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << QVersionNumber(1, 14, 0) << QString();
    QTest::newRow("px4 unknown") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << notSet << unknown;
    QTest::newRow("copter below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << QVersionNumber(4, 4, 4) << unsupported.arg("4.4.4", "4.5.0");
    QTest::newRow("copter minimum") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << QVersionNumber(4, 5, 0) << QString();
    QTest::newRow("copter unknown") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << notSet << unknown;
    QTest::newRow("plane below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_FIXED_WING << QVersionNumber(4, 4, 4) << unsupported.arg("4.4.4", "4.5.0");
    QTest::newRow("rover below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_GROUND_ROVER << QVersionNumber(4, 4, 0) << unsupported.arg("4.4.0", "4.5.0");
    QTest::newRow("sub below") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_SUBMARINE << QVersionNumber(4, 1, 2) << unsupported.arg("4.1.2", "4.5.0");
    QTest::newRow("sub minimum") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_SUBMARINE << QVersionNumber(4, 5, 0) << QString();
    QTest::newRow("generic has no minimum") << MAV_AUTOPILOT_GENERIC << MAV_TYPE_QUADROTOR << notSet << QString();
}

void FirmwarePluginTest::_minimumSupportedVersionWarning()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(MAV_TYPE, vehicleType);
    QFETCH(QVersionNumber, version);
    QFETCH(QString, expectedWarning);

    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    Vehicle vehicle(autopilot, vehicleType);
    if (version.isNull()) {
        vehicle.setFirmwareVersion(Vehicle::versionNotSetValue, Vehicle::versionNotSetValue, Vehicle::versionNotSetValue);
    } else {
        vehicle.setFirmwareVersion(version.majorVersion(), version.minorVersion(), version.microVersion());
    }

    // An app message which is not expected fails the test
    if (!expectedWarning.isEmpty()) {
        expectAppMessage(QRegularExpression(expectedWarning));
    }
    vehicle.firmwarePlugin()->checkMinimumSupportedVersion(&vehicle);
    if (!expectedWarning.isEmpty()) {
        verifyExpectedLogMessage();
    }
}

void FirmwarePluginTest::_guidedActionFlightModes_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<MAV_TYPE>("vehicleType");
    QTest::addColumn<bool>("guidedTakeoff");
    QTest::addColumn<bool>("armMissionInGuided");

    QTest::newRow("px4") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << false << false;
    QTest::newRow("copter") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << true << true;
    QTest::newRow("plane") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_FIXED_WING << false << false;
    QTest::newRow("vtol") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_VTOL_TILTROTOR << true << false;
}

void FirmwarePluginTest::_guidedActionFlightModes()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(MAV_TYPE, vehicleType);
    QFETCH(bool, guidedTakeoff);
    QFETCH(bool, armMissionInGuided);

    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    Vehicle vehicle(autopilot, vehicleType);
    const FirmwarePlugin* const plugin = vehicle.firmwarePlugin();
    const auto* const apm = qobject_cast<const APMFirmwarePlugin*>(plugin);
    QVERIFY(!guidedTakeoff || apm);
    QVERIFY(!armMissionInGuided || apm);
    const QString takeoffMode = guidedTakeoff ? apm->guidedFlightMode() : plugin->takeOffFlightMode();
    const QString missionMode = plugin->missionFlightMode();
    QVERIFY(!takeoffMode.isEmpty());
    QVERIFY(!missionMode.isEmpty());

    const auto takeoff = plugin->guidedActionFlightModes(vehicle, FirmwarePlugin::GuidedAction::Takeoff);
    QCOMPARE(takeoff.armFlightMode, takeoffMode);
    QCOMPARE(takeoff.targetFlightMode, takeoffMode);
    const auto mission = plugin->guidedActionFlightModes(vehicle, FirmwarePlugin::GuidedAction::StartMission);
    QCOMPARE(mission.armFlightMode, armMissionInGuided ? apm->guidedFlightMode() : missionMode);
    QCOMPARE(mission.targetFlightMode, missionMode);
}

void FirmwarePluginTest::_arduSubHasNoRtlFlightMode()
{
    QVERIFY(ArduSubFirmwarePlugin().rtlFlightMode().isEmpty());
    QVERIFY(!ArduCopterFirmwarePlugin().rtlFlightMode().isEmpty());
}

void FirmwarePluginTest::_apmSplineWaypointOnlyForMultiRotor_data()
{
    QTest::addColumn<QGCMAVLink::VehicleClass_t>("vehicleClass");
    QTest::addColumn<bool>("expected");

    QTest::newRow("generic") << QGCMAVLink::VehicleClassGeneric << true;
    QTest::newRow("multirotor") << QGCMAVLink::VehicleClassMultiRotor << true;
    QTest::newRow("fixed wing") << QGCMAVLink::VehicleClassFixedWing << false;
    QTest::newRow("vtol") << QGCMAVLink::VehicleClassVTOL << false;
    QTest::newRow("rover") << QGCMAVLink::VehicleClassRoverBoat << false;
    QTest::newRow("sub") << QGCMAVLink::VehicleClassSub << false;
}

void FirmwarePluginTest::_apmSplineWaypointOnlyForMultiRotor()
{
    QFETCH(QGCMAVLink::VehicleClass_t, vehicleClass);
    QFETCH(bool, expected);

    const QList<MAV_CMD> commands = ArduCopterFirmwarePlugin().supportedMissionCommands(vehicleClass);
    QCOMPARE(commands.contains(MAV_CMD_NAV_SPLINE_WAYPOINT), expected);
}

void FirmwarePluginTest::_pressureOffsetRepresentativeValues_data()
{
    QTest::addColumn<quint32>("pressure");
    QTest::addColumn<qreal>("expectedOffset");

    QTest::newRow("sea level") << quint32{101325} << qreal{0.0};
    QTest::newRow("approximately 1000 meters") << quint32{90000} << qreal{-993.7585724004891};
    QTest::newRow("high altitude") << quint32{70000} << qreal{-3027.783111644925};
}

void FirmwarePluginTest::_pressureOffsetRepresentativeValues()
{
    QFETCH(quint32, pressure);
    QFETCH(qreal, expectedOffset);

    const qreal offset = APMFirmwarePlugin::calcAltOffsetP(101325, pressure);
    QVERIFY2(qAbs(offset - expectedOffset) < 1e-9, qPrintable(QStringLiteral("offset %1 differs from %2").arg(offset).arg(expectedOffset)));
}

void FirmwarePluginTest::_temperatureAdjustedOffsetRepresentativeValues_data()
{
    QTest::addColumn<quint32>("pressure");
    QTest::addColumn<qreal>("temperature");
    QTest::addColumn<qreal>("expectedOffset");

    QTest::newRow("sea level") << quint32{101325} << qreal{15.0} << qreal{0.0};
    QTest::newRow("moderate altitude warm") << quint32{90000} << qreal{15.0} << qreal{-994.2761179120674};
    QTest::newRow("high altitude cold") << quint32{70000} << qreal{-40.0} << qreal{-2451.1375213708234};
}

void FirmwarePluginTest::_temperatureAdjustedOffsetRepresentativeValues()
{
    QFETCH(quint32, pressure);
    QFETCH(qreal, temperature);
    QFETCH(qreal, expectedOffset);

    const qreal offset = APMFirmwarePlugin::calcAltOffsetPT(101325, 15.0, pressure, temperature);
    QVERIFY2(qAbs(offset - expectedOffset) < 1e-9, qPrintable(QStringLiteral("offset %1 differs from %2").arg(offset).arg(expectedOffset)));
}

void FirmwarePluginTest::_pressureOffsetMonotonic()
{
    const qreal sea = APMFirmwarePlugin::calcAltOffsetP(101325, 101325);
    const qreal midAltitude = APMFirmwarePlugin::calcAltOffsetP(101325, 90000);
    const qreal highAltitude = APMFirmwarePlugin::calcAltOffsetP(101325, 70000);

    QCOMPARE(sea, 0.0);
    QVERIFY(midAltitude < sea);
    QVERIFY(highAltitude < midAltitude);
}

namespace {

/// Parameters of a bundled ArduPilot metadata file by name, or empty when the file is not bundled
QJsonObject apmParamMetaData(const QString& vehicle, int minorVersion)
{
    QFile file(QStringLiteral(":/FirmwarePlugin/APM/APMParameterFactMetaData.%1.4.%2.json").arg(vehicle).arg(minorVersion));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    QJsonObject params;
    const QJsonObject groups = QJsonDocument::fromJson(file.readAll()).object();
    for (const QJsonValue& group : groups) {
        const QJsonObject groupParams = group.toObject();
        for (auto it = groupParams.constBegin(); it != groupParams.constEnd(); ++it) {
            params.insert(it.key(), it.value());
        }
    }
    return params;
}

std::unique_ptr<FirmwarePlugin> apmFirmwarePlugin(const QString& vehicle)
{
    if (vehicle == QStringLiteral("Copter")) {
        return std::make_unique<ArduCopterFirmwarePlugin>();
    }
    if (vehicle == QStringLiteral("Plane")) {
        return std::make_unique<ArduPlaneFirmwarePlugin>();
    }
    if (vehicle == QStringLiteral("Rover")) {
        return std::make_unique<ArduRoverFirmwarePlugin>();
    }
    return std::make_unique<ArduSubFirmwarePlugin>();
}

}  // namespace

void FirmwarePluginTest::_successiveParameterRenames()
{
    class RenamingFirmware final : public FirmwarePlugin
    {
    public:
        const remapParamNameMajorVersionMap_t& paramNameRemapMajorVersionMap() const override { return remaps; }
        int remapParamNameHigestMinorVersionNumber(int major) const override { return major == 4 ? 8 : Vehicle::versionNotSetValue; }

        remapParamNameMajorVersionMap_t remaps;
    };

    RenamingFirmware plugin;
    const QString current = QStringLiteral("CURRENT");
    const QString previous = QStringLiteral("PREVIOUS");
    const QString original = QStringLiteral("ORIGINAL");
    plugin.remaps[4][8][current] = previous;
    plugin.remaps[4][6][previous] = original;

    QCOMPARE(plugin.remapParamName(current, 4, 8), current);
    QCOMPARE(plugin.remapParamName(current, 4, 6), previous);
    QCOMPARE(plugin.remapParamName(current, 4, 5), original);
    QCOMPARE(plugin.remapParamName(current, Vehicle::versionNotSetValue, Vehicle::versionNotSetValue), current);
}

void FirmwarePluginTest::_apmRemapEntriesAreStraightRenames_data()
{
    QTest::addColumn<QString>("vehicle");

    QTest::newRow("copter") << QStringLiteral("Copter");
    QTest::newRow("plane") << QStringLiteral("Plane");
    QTest::newRow("rover") << QStringLiteral("Rover");
    QTest::newRow("sub") << QStringLiteral("Sub");
}

// A remapped name is read and written with the new name's metadata, so the old parameter must hold the same kind of value
void FirmwarePluginTest::_apmRemapEntriesAreStraightRenames()
{
    QFETCH(QString, vehicle);

    const std::unique_ptr<FirmwarePlugin> plugin = apmFirmwarePlugin(vehicle);
    const FirmwarePlugin::remapParamNameMinorVersionRemapMap_t minorVersionRemaps = plugin->paramNameRemapMajorVersionMap().value(4);
    QVERIFY(!minorVersionRemaps.isEmpty());

    for (auto minorIt = minorVersionRemaps.constBegin(); minorIt != minorVersionRemaps.constEnd(); ++minorIt) {
        const int renamedIn = minorIt.key();
        const QJsonObject renamedParams = apmParamMetaData(vehicle, renamedIn);
        QVERIFY2(!renamedParams.isEmpty(), qPrintable(QStringLiteral("no metadata for %1 4.%2").arg(vehicle).arg(renamedIn)));

        QJsonObject previousParams;
        for (int minor = renamedIn - 1; (minor >= 0) && previousParams.isEmpty(); minor--) {
            previousParams = apmParamMetaData(vehicle, minor);
        }
        QVERIFY2(!previousParams.isEmpty(), qPrintable(QStringLiteral("no metadata for %1 before 4.%2").arg(vehicle).arg(renamedIn)));

        const FirmwarePlugin::remapParamNameMap_t& remap = minorIt.value();
        for (auto it = remap.constBegin(); it != remap.constEnd(); ++it) {
            const QString entry = QStringLiteral("%1 4.%2 %3 <- %4").arg(vehicle).arg(renamedIn).arg(it.key(), it.value());
            QVERIFY2(renamedParams.contains(it.key()), qPrintable(entry + QStringLiteral(": new name missing")));
            QVERIFY2(previousParams.contains(it.value()), qPrintable(entry + QStringLiteral(": old name missing")));
            QVERIFY2(!renamedParams.contains(it.value()), qPrintable(entry + QStringLiteral(": old name still present")));

            const QJsonObject renamed = renamedParams.value(it.key()).toObject();
            const QJsonObject previous = previousParams.value(it.value()).toObject();
            for (const QString& field : {QStringLiteral("Units"), QStringLiteral("Values"), QStringLiteral("Bitmask")}) {
                QVERIFY2(renamed.value(field) == previous.value(field), qPrintable(entry + QStringLiteral(": %1 differs").arg(field)));
            }
        }
    }
}

void FirmwarePluginCommandTest::_motorInterlock_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("firmware");
    QTest::addColumn<MAV_TYPE>("vehicleType");
    QTest::addColumn<bool>("enable");

    QTest::newRow("px4-unsupported") << MAV_AUTOPILOT_PX4 << MAV_TYPE_QUADROTOR << true;
    if (apmFirmwareSupported()) {
        QTest::newRow("ardupilot-enable") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << true;
        QTest::newRow("ardupilot-disable") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_QUADROTOR << false;
        QTest::newRow("ardupilot-generic-plugin") << MAV_AUTOPILOT_ARDUPILOTMEGA << MAV_TYPE_AIRSHIP << true;
    }
}

void FirmwarePluginCommandTest::_motorInterlock()
{
    QFETCH(MAV_AUTOPILOT, firmware);
    QFETCH(MAV_TYPE, vehicleType);
    QFETCH(bool, enable);

    auto* const config = new MockConfiguration(QStringLiteral("Motor interlock"));
    config->setFirmwareType(firmware);
    config->setVehicleType(vehicleType);
    config->setInitialConnect(false);
    QVERIFY_NO_FAILURE(_connectMockLink([config] { return MockLink::startMockLink(config); }, WaitFor::Vehicle));
    QCOMPARE(vehicle()->vehicleType(), vehicleType);

    // MockLink records the auxiliary command but does not implement the motor switch.
    const bool supported = firmware == MAV_AUTOPILOT_ARDUPILOTMEGA;
    if (supported) {
        ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression("command not supported"));
    }
    vehicle()->motorInterlock(enable);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicle()->isMavCommandPending(vehicle()->defaultComponentId(), MAV_CMD_DO_AUX_FUNCTION), TestTimeout::mediumMs());
    QCOMPARE(mockLink()->receivedMavCommandCount(MAV_CMD_DO_AUX_FUNCTION), supported ? 1 : 0);
    if (!supported) {
        return;
    }

    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavCommand(MAV_CMD_DO_AUX_FUNCTION, message));
    QCOMPARE(message.msgid, static_cast<uint32_t>(MAVLINK_MSG_ID_COMMAND_LONG));
    mavlink_command_long_t command{};
    mavlink_msg_command_long_decode(&message, &command);
    QCOMPARE(command.target_component, vehicle()->defaultComponentId());
    QCOMPARE(command.param1, static_cast<float>(APM::AUX_FUNC::MOTOR_INTERLOCK));
    QCOMPARE(command.param2, static_cast<float>(enable ? MAV_CMD_DO_AUX_FUNCTION_SWITCH_LEVEL_HIGH : MAV_CMD_DO_AUX_FUNCTION_SWITCH_LEVEL_LOW));
}

UT_REGISTER_TEST(FirmwarePluginTest)
UT_REGISTER_TEST(FirmwarePluginCommandTest)
