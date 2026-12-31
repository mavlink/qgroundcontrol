#include "VehicleFactGroupTest.h"

#include <QtGui/QVector3D>

#include "EscStatusFactGroupListModel.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "Vehicle.h"
#include "VehicleFactGroup.h"

UT_REGISTER_TEST(VehicleFactGroupTest)

void VehicleFactGroupTest::_attitudeSource()
{
    Vehicle receiver(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    mavlink_message_t euler{};
    mavlink_message_t quaternion{};
    const mavlink_attitude_t level{};
    mavlink_attitude_quaternion_t identity{};
    identity.q1 = 1.0f;
    (void) mavlink_msg_attitude_encode(receiver.id(), receiver.compId(), &euler, &level);
    (void) mavlink_msg_attitude_quaternion_encode(receiver.id(), receiver.compId(), &quaternion, &identity);

    for (const auto& message : {euler, quaternion}) {
        receiver.roll()->setRawValue(42.0);
        auto other = message;
        ++other.sysid;
        receiver.handleMessage(&receiver, other);
        QCOMPARE(receiver.roll()->rawValue().toDouble(), 42.0);
        other = message;
        ++other.compid;
        receiver.handleMessage(&receiver, other);
        QCOMPARE(receiver.roll()->rawValue().toDouble(), 42.0);
        receiver.handleMessage(&receiver, message);
        QCOMPARE(receiver.roll()->rawValue().toDouble(), 0.0);
    }
}

void VehicleFactGroupTest::_escGroupDiscovery()
{
    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4));
    mavlink_message_t message{};
    mavlink_esc_info_t info{};
    info.index = 4;
    info.count = 8;
    info.error_count[3] = 17;
    (void) mavlink_msg_esc_info_encode(vehicle()->id(), vehicle()->compId(), &message, &info);
    mockLink()->respondWithMavlinkMessage(message);

    const QString name = QStringLiteral("escStatus7");
    QTRY_VERIFY_WITH_TIMEOUT(vehicle()->factGroups().contains(name), TestTimeout::mediumMs());
    auto* const esc = qobject_cast<EscStatusFactGroup*>(vehicle()->getFactGroup(name));
    QVERIFY(esc);
    QCOMPARE(esc->errorCount()->rawValue().toUInt(), 17U);

    mavlink_esc_status_t status{};
    status.index = info.index;
    status.rpm[3] = 1200;
    (void) mavlink_msg_esc_status_encode(vehicle()->id(), vehicle()->compId(), &message, &status);
    mockLink()->respondWithMavlinkMessage(message);
    QTRY_COMPARE_WITH_TIMEOUT(esc->rpm()->rawValue().toInt(), 1200, TestTimeout::mediumMs());
}

void VehicleFactGroupTest::_attitudeQuaternionReprOffsetRates_data()
{
    QTest::addColumn<QVector3D>("bodyRates");
    QTest::addColumn<QVector3D>("displayRates");

    // PX4 tailsitter in fixed-wing mode: repr_offset_q is +90 deg about pitch, so display X is body -Z
    QTest::newRow("yaw") << QVector3D(0.0f, 0.0f, 0.5f) << QVector3D(-0.5f, 0.0f, 0.0f);
    QTest::newRow("roll") << QVector3D(0.5f, 0.0f, 0.0f) << QVector3D(0.0f, 0.0f, 0.5f);
    QTest::newRow("pitch") << QVector3D(0.0f, 0.3f, 0.0f) << QVector3D(0.0f, 0.3f, 0.0f);
}

void VehicleFactGroupTest::_attitudeQuaternionReprOffsetRates()
{
    QFETCH(QVector3D, bodyRates);
    QFETCH(QVector3D, displayRates);

    const float reprOffset[4] = {static_cast<float>(M_SQRT1_2), 0.0f, static_cast<float>(M_SQRT1_2), 0.0f};
    mavlink_message_t message{};
    (void) mavlink_msg_attitude_quaternion_pack(1, MAV_COMP_ID_AUTOPILOT1, &message, 0, 1.0f, 0.0f, 0.0f, 0.0f, bodyRates.x(), bodyRates.y(), bodyRates.z(), reprOffset);

    VehicleFactGroup factGroup;
    factGroup.handleMessage(nullptr, message);

    QVERIFY(qAbs(factGroup.rollRate()->rawValue().toDouble() - qRadiansToDegrees(displayRates.x())) < 1e-3);
    QVERIFY(qAbs(factGroup.pitchRate()->rawValue().toDouble() - qRadiansToDegrees(displayRates.y())) < 1e-3);
    QVERIFY(qAbs(factGroup.yawRate()->rawValue().toDouble() - qRadiansToDegrees(displayRates.z())) < 1e-3);
}

void VehicleFactGroupTest::_altitudeTuningSetpoint_data()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<int>("componentId");
    QTest::addColumn<int>("majorVersion");
    QTest::addColumn<int>("minorVersion");
    QTest::addColumn<int>("patchVersion");
    QTest::addColumn<float>("altError");
    QTest::addColumn<double>("expectedSetpoint");

    constexpr MAV_AUTOPILOT px4 = MAV_AUTOPILOT_PX4;
    constexpr MAV_AUTOPILOT ardupilot = MAV_AUTOPILOT_ARDUPILOTMEGA;
    constexpr int autopilotComp = MAV_COMP_ID_AUTOPILOT1;
    constexpr int companionComp = MAV_COMP_ID_ONBOARD_COMPUTER;

    // altitudeTuning reads -5 m. PX4 sends alt_error as setpoint minus current altitude.
    QTest::newRow("px4-1.14-below-setpoint") << px4 << autopilotComp << 1 << 14 << 0 << 3.0f << -2.0;
    QTest::newRow("px4-1.14-above-setpoint") << px4 << autopilotComp << 1 << 14 << 0 << -3.0f << -8.0;
    // Until AUTOPILOT_VERSION arrives, the current convention is assumed. The copy keeps operator<< from
    // binding a reference to versionNotSetValue, which has no out-of-line definition.
    const int notSet = Vehicle::versionNotSetValue;
    QTest::newRow("arducopter-version-not-set") << ardupilot << autopilotComp << notSet << notSet << notSet << 3.0f << -2.0;
    // ArduCopter sends setpoint minus current altitude, as Plane, QuadPlane and Sub do
    QTest::newRow("arducopter-4.6-below-setpoint") << ardupilot << autopilotComp << 4 << 6 << 0 << 3.0f << -2.0;
    QTest::newRow("arducopter-4.6-above-setpoint") << ardupilot << autopilotComp << 4 << 6 << 0 << -3.0f << -8.0;
    // except 4.7.0 through 4.7.3, which send current altitude minus setpoint
    QTest::newRow("arducopter-4.7.0-below-setpoint") << ardupilot << autopilotComp << 4 << 7 << 0 << -3.0f << -2.0;
    QTest::newRow("arducopter-4.7.3-below-setpoint") << ardupilot << autopilotComp << 4 << 7 << 3 << -3.0f << -2.0;
    QTest::newRow("arducopter-4.7.3-above-setpoint") << ardupilot << autopilotComp << 4 << 7 << 3 << 3.0f << -8.0;
    QTest::newRow("arducopter-4.7.4-below-setpoint") << ardupilot << autopilotComp << 4 << 7 << 4 << 3.0f << -2.0;
    // Only the autopilot runs the firmware whose version is checked, so other components are left alone
    QTest::newRow("arducopter-4.7.3-companion") << ardupilot << companionComp << 4 << 7 << 3 << 3.0f << -2.0;
}

void VehicleFactGroupTest::_altitudeTuningSetpoint()
{
    QFETCH(MAV_AUTOPILOT, autopilot);
    QFETCH(int, componentId);
    QFETCH(int, majorVersion);
    QFETCH(int, minorVersion);
    QFETCH(int, patchVersion);
    QFETCH(float, altError);
    QFETCH(double, expectedSetpoint);

    if ((autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    QVERIFY_NO_FAILURE(_connectMockLink(autopilot));
    QVERIFY(vehicle());
    QCOMPARE(vehicle()->px4Firmware(), autopilot == MAV_AUTOPILOT_PX4);
    QCOMPARE(vehicle()->apmFirmware(), autopilot == MAV_AUTOPILOT_ARDUPILOTMEGA);
    vehicle()->setFirmwareVersion(majorVersion, minorVersion, patchVersion);

    // Sent through MockLink, so the messages take the same path into Vehicle as real telemetry
    const quint32 systemId = mockLink()->vehicleId();
    mavlink_message_t message{};

    // the first VFR_HUD sets the offset that altitudeTuning is relative to
    for (const float alt : {100.0f, 95.0f}) {
        mavlink_vfr_hud_t vfrHud{};
        vfrHud.alt = alt;
        (void) mavlink_msg_vfr_hud_encode(systemId, MAV_COMP_ID_AUTOPILOT1, &message, &vfrHud);
        mockLink()->respondWithMavlinkMessage(message);
    }
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->altitudeTuning()->rawValue().toDouble(), -5.0, TestTimeout::mediumMs());

    mavlink_nav_controller_output_t navControllerOutput{};
    navControllerOutput.alt_error = altError;
    (void) mavlink_msg_nav_controller_output_encode(systemId, static_cast<uint8_t>(componentId), &message, &navControllerOutput);
    mockLink()->respondWithMavlinkMessage(message);
    QTRY_COMPARE_WITH_TIMEOUT(vehicle()->altitudeTuningSetpoint()->rawValue().toDouble(), expectedSetpoint, TestTimeout::mediumMs());
}
