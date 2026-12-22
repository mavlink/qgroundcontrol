#include "MockJoystickTest.h"

#include <memory>

#include "JoystickSDL.h"
#include "MockJoystick.h"

void MockJoystickTest::initTestCase()
{
    UnitTest::initTestCase();
    QVERIFY(JoystickSDL::init());
}

void MockJoystickTest::_createTest()
{
    // buttonCount() includes four virtual buttons per hat
    std::unique_ptr<MockJoystick> mock(MockJoystick::create());
    QVERIFY(mock && mock->isValid());
    QCOMPARE(mock->axisCount(), 6);
    QCOMPARE(mock->buttonCount(), 16 + 4);

    mock.reset(MockJoystick::create(QStringLiteral("Custom Controller"), 8, 24, 2));
    QVERIFY(mock && mock->isValid());
    QCOMPARE(mock->axisCount(), 8);
    QCOMPARE(mock->buttonCount(), 24 + 8);
}

void MockJoystickTest::_virtualInputsTest()
{
    const std::unique_ptr<MockJoystick> mock(MockJoystick::create(QStringLiteral("Virtual Inputs"), 6, 16, 2));
    QVERIFY(mock && mock->isValid());

    for (int axis = 0; axis < 6; ++axis) {
        QVERIFY(mock->setAxis(axis, Joystick::AxisMin));
        QVERIFY(mock->setAxis(axis, Joystick::AxisMax));
        QVERIFY(mock->setAxis(axis, 0));
    }
    for (int button = 0; button < 16; ++button) {
        QVERIFY(mock->pressButton(button));
        QVERIFY(mock->releaseButton(button));
    }
    for (const auto direction : {Joystick::HatUp, Joystick::HatRight, Joystick::HatDown, Joystick::HatLeft, Joystick::HatRightUp, Joystick::HatRightDown,
                                 Joystick::HatLeftUp, Joystick::HatLeftDown, Joystick::HatCentered}) {
        QVERIFY(mock->setHat(0, direction));
        QVERIFY(mock->setHat(1, direction));
    }
}

UT_REGISTER_TEST(MockJoystickTest, TestLabel::Unit, TestLabel::Joystick)
