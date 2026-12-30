#include "JoystickVehicleTest.h"

#include <QtTest/QSignalSpy>

#include "JoystickManager.h"
#include "JoystickSettings.h"
#include "Vehicle.h"

void JoystickVehicleTest::init()
{
    VehicleTest::init();
    QVERIFY(vehicle());

    // Calibrated, with each stick 60% of the way from the center to its end
    _joystick = std::make_unique<StubJoystick>(QStringLiteral("Vehicle Controller"), 4);
    _joystick->axisValues = {600, 600, 600, 600};
    const QList<Joystick::AxisFunction_t> functions = {Joystick::rollFunction, Joystick::pitchFunction, Joystick::yawFunction, Joystick::throttleFunction};
    for (int axis = 0; axis < functions.count(); axis++) {
        _joystick->setAxisCalibration(axis, {.min = -1000, .max = 1000});
        _joystick->_setJoystickAxisForAxisFunction(functions[axis], axis);
    }
    _joystick->settings()->calibrated()->setRawValue(true);
    _joystick->settings()->throttleModeCenterZero()->setRawValue(false);

    JoystickManager* const manager = JoystickManager::instance();
    manager->setActiveJoystickEnabledForActiveVehicle(true);
    manager->_activeJoystick = _joystick.get();
}

void JoystickVehicleTest::cleanup()
{
    if (_joystick) {
        _joystick->_stopAllPollingForVehicle();
    }
    JoystickManager* const manager = JoystickManager::instance();
    manager->_activeJoystick = nullptr;
    manager->setActiveJoystickEnabledForActiveVehicle(false);
    _joystick.reset();
    VehicleTest::cleanup();
}

void JoystickVehicleTest::_deadbandPerStickTest()
{
    JoystickSettings* const settings = _joystick->settings();
    settings->rollDeadbandPct()->setRawValue(10);
    settings->pitchDeadbandPct()->setRawValue(20);
    settings->yawDeadbandPct()->setRawValue(30);
    settings->throttleDeadbandPct()->setRawValue(40);

    QSignalSpy valuesSpy(_joystick.get(), &Joystick::axisValues);
    _joystick->_startPollingForVehicle(*vehicle());
    QTRY_VERIFY_WITH_TIMEOUT(!valuesSpy.isEmpty(), TestTimeout::mediumMs());

    // The polling thread adds to the spy's list
    _joystick->_stopAllPollingForVehicle();
    const QList<QVariant> values = valuesSpy.first();
    QCOMPARE_LT(qAbs(values[0].toFloat() - (0.5f / 0.9f)), 0.0001f);
    QCOMPARE_LT(qAbs(values[1].toFloat() - (0.4f / 0.8f)), 0.0001f);
    QCOMPARE_LT(qAbs(values[2].toFloat() - (0.3f / 0.7f)), 0.0001f);
    // Throttle is sent as 0 to 1 with the center at 0.5
    QCOMPARE_LT(qAbs(values[3].toFloat() - (0.5f + ((0.2f / 0.6f) / 2.0f))), 0.0001f);
}

void JoystickVehicleTest::_placeholderAxisValuesNotSentTest()
{
    _joystick->axisValuesReported = false;
    QSignalSpy valuesSpy(_joystick.get(), &Joystick::axisValues);
    _joystick->_startPollingForVehicle(*vehicle());

    // The second check means that the first axis update is over
    QTRY_VERIFY_WITH_TIMEOUT(_joystick->axisValuesReportedChecks >= 2, TestTimeout::mediumMs());
    QCOMPARE(valuesSpy.count(), 0);

    _joystick->axisValuesReported = true;
    QTRY_VERIFY_WITH_TIMEOUT(!valuesSpy.isEmpty(), TestTimeout::mediumMs());
}

UT_REGISTER_TEST(JoystickVehicleTest)
