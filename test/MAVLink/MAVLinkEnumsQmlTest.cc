#include "MAVLinkEnumsQmlTest.h"

#include <QtCore/QMetaEnum>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtTest/QTest>

#include "MAVLinkEnums.h"
#include "MAVLinkEnumsQml.h"
#include "SigningFailure.h"
#include "SigningStatus.h"

void MAVLinkEnumsQmlTest::_metaObjectExposesEveryEnumerator()
{
    const QMetaObject& metaObject = MAVLinkEnums::staticMetaObject;

    // moc ignores `using ::NAME;` aliases, which registered no enums at all.
    QVERIFY(metaObject.enumeratorCount() > 100);
    for (int i = 0; i < metaObject.enumeratorCount(); ++i) {
        const QMetaEnum metaEnum = metaObject.enumerator(i);
        QVERIFY2(metaEnum.keyCount() > 0, metaEnum.name());
    }

    const int index = metaObject.indexOfEnumerator("MAV_BATTERY_CHARGE_STATE");
    QVERIFY(index >= 0);
    const QMetaEnum chargeState = metaObject.enumerator(index);
    QCOMPARE(chargeState.keyToValue("MAV_BATTERY_CHARGE_STATE_OK"), static_cast<int>(MAV_BATTERY_CHARGE_STATE_OK));
    QCOMPARE(chargeState.keyToValue("MAV_BATTERY_CHARGE_STATE_CRITICAL"), static_cast<int>(MAV_BATTERY_CHARGE_STATE_CRITICAL));

#ifdef HAVE_ENUM_EFI_PERFORMANCE_STATUS_FLAGS
    const QMetaEnum efiFlags = QMetaEnum::fromType<MAVLinkEnums::EFI_PERFORMANCE_STATUS_FLAGS>();
    QVERIFY(efiFlags.is64Bit());
    const auto preheat = efiFlags.keyToValue64("EFI_PERFORMANCE_STATUS_FLAGS_PREHEAT_ACTIVE");
    QVERIFY(preheat.has_value());
    QCOMPARE(*preheat, quint64{1} << 32);
    const auto egrFault = efiFlags.keyToValue64("EFI_PERFORMANCE_STATUS_FLAGS_EGR_SYSTEM_FAULT");
    QVERIFY(egrFault.has_value());
    QCOMPARE(*egrFault, quint64{1} << 39);
#endif
}

void MAVLinkEnumsQmlTest::_qmlReadsMavlinkValues()
{
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qml"));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQml
        import QGroundControl

        QtObject {
            property var chargeStateOk:       MAVLinkEnums.MAV_BATTERY_CHARGE_STATE_OK
            property var chargeStateCritical: MAVLinkEnums.MAV_BATTERY_CHARGE_STATE_CRITICAL
            property var gpsSensor:           MAVLinkEnums.MAV_SYS_STATUS_SENSOR_GPS
            property var gripperGrab:         MAVLinkEnums.GRIPPER_ACTION_GRAB
            property var sensorMask:          MAVLinkEnums.MAV_SYS_STATUS_SENSOR_3D_GYRO | MAVLinkEnums.MAV_SYS_STATUS_SENSOR_GPS

            property signingStatus status
            property signingFailure failure
            readonly property bool enabling: status.state === SigningStatus.State.Enabling
            readonly property bool unreachable: failure.reason === SigningFailure.Reason.VehicleUnreachable
        }
    )",
                      QUrl());
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));

    const QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    // With the broken generator every property below is undefined (invalid QVariant).
    const auto valueOf = [&object](const char* name) {
        const QVariant value = object->property(name);
        return value.isValid() && !value.isNull() ? value.toLongLong() : -1LL;
    };
    QCOMPARE(valueOf("chargeStateOk"), static_cast<qlonglong>(MAV_BATTERY_CHARGE_STATE_OK));
    QCOMPARE(valueOf("chargeStateCritical"), static_cast<qlonglong>(MAV_BATTERY_CHARGE_STATE_CRITICAL));
    QCOMPARE(valueOf("gpsSensor"), static_cast<qlonglong>(MAV_SYS_STATUS_SENSOR_GPS));
    QCOMPARE(valueOf("gripperGrab"), static_cast<qlonglong>(GRIPPER_ACTION_GRAB));
    QCOMPARE(valueOf("sensorMask"), static_cast<qlonglong>(MAV_SYS_STATUS_SENSOR_3D_GYRO | MAV_SYS_STATUS_SENSOR_GPS));

    SigningStatus status;
    status.state = SigningStatus::State::Enabling;
    SigningFailure failure;
    failure.reason = SigningFailure::Reason::VehicleUnreachable;
    QVERIFY(object->setProperty("status", QVariant::fromValue(status)));
    QVERIFY(object->setProperty("failure", QVariant::fromValue(failure)));
    QVERIFY(object->property("enabling").toBool());
    QVERIFY(object->property("unreachable").toBool());
}

UT_REGISTER_TEST(MAVLinkEnumsQmlTest)
