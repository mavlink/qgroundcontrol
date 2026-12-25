#include "JoystickSetupUITest.h"

#include <QtCore/QPointer>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QTest>

#include "Fact.h"
#include "Joystick.h"
#include "JoystickManager.h"
#include "JoystickManagerSettings.h"
#include "JoystickSettings.h"
#include "MockLink.h"
#include "SettingsManager.h"
#include "WheelJoystick.h"

UT_REGISTER_TEST(JoystickSetupUITest)

namespace {

const QString kWheelName = QStringLiteral("JoystickSetupUITest Wheel");

constexpr int kButtonsTab = 0;
constexpr int kAxesTab = 1;
constexpr int kMixingTab = 2;
constexpr int kSettingsTab = 3;

const QString kFlickable = QStringLiteral("setupPage_flickable");

Fact* activeJoystickName()
{
    return SettingsManager::instance()->joystickManagerSettings()->activeJoystickName();
}

}  // namespace

JoystickSetupUITest::JoystickSetupUITest() = default;

JoystickSetupUITest::~JoystickSetupUITest() = default;

void JoystickSetupUITest::cleanup()
{
    stopUI();

    JoystickManager* const manager = JoystickManager::instance();
    manager->setCommandActions({});
    if (_wheel) {
        activeJoystickName()->setRawValue(QString());
        (void) manager->_name2JoystickMap.remove(kWheelName);
        _wheel.reset();
    }

    VehicleConfigUITestBase::cleanup();
}

Joystick* JoystickSetupUITest::_openJoystickPage(int tabIndex)
{
    // The wheel is connected and picked as the active joystick, which starts polling it for the setup page
    JoystickManager* const manager = JoystickManager::instance();
    _wheel = std::make_unique<WheelJoystick>(kWheelName);
    manager->_name2JoystickMap.insert(kWheelName, _wheel.get());
    activeJoystickName()->setRawValue(kWheelName);
    if (manager->activeJoystick() != _wheel.get()) {
        QTest::qFail("Wheel is not the active joystick", __FILE__, __LINE__);
        return nullptr;
    }

    navigateToConfigureView();
    if (QTest::currentTestFailed() || !clickSidebarButton(QStringLiteral("vehicleConfig_comp_Joystick"))) {
        return nullptr;
    }
    QQuickItem* const tabs = findVisibleItem(_rootItem, QStringLiteral("joystickSetup_tabs"), 3000);
    if (!tabs) {
        QTest::qFail("Joystick setup tabs not found", __FILE__, __LINE__);
        return nullptr;
    }
    tabs->setProperty("currentIndex", tabIndex);
    return _wheel.get();
}

void JoystickSetupUITest::_calibrate()
{
    _wheel->startAxisCalibration();
    _wheel->setPosition(Joystick::AxisMin, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored);
    _wheel->_recordAxisCalibrationValues(_wheel->axisValues());
    _wheel->setPosition(Joystick::AxisMax, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored);
    _wheel->_recordAxisCalibrationValues(_wheel->axisValues());
    _wheel->setPosition(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
    _wheel->_recordAxisCalibrationValues(_wheel->axisValues());
    _wheel->finishAxisCalibration();
}

void JoystickSetupUITest::_moveWheel(int steering, int gas, int brake)
{
    _wheel->setPosition(steering, gas, brake);
}

QString JoystickSetupUITest::_text(const QString& objectName) const
{
    QQuickItem* const item = findItem(_rootItem, objectName);
    return item ? item->property("text").toString() : QString();
}

bool JoystickSetupUITest::_enterText(const QString& objectName, const QString& text)
{
    QQuickItem* const field = findVisibleItem(_rootItem, objectName);
    if (!field) {
        return false;
    }
    field->forceActiveFocus();
    field->setProperty("text", text);
    return QMetaObject::invokeMethod(field, "editingFinished");
}

bool JoystickSetupUITest::_activate(const QString& objectName, int index)
{
    QQuickItem* const combo = findVisibleItem(_rootItem, objectName);
    if (!combo) {
        return false;
    }
    combo->setProperty("currentIndex", index);
    return QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, index));
}

bool JoystickSetupUITest::_click(const QString& objectName)
{
    return clickButtonScrolled(objectName, kFlickable);
}

bool JoystickSetupUITest::_trigger(const QString& objectName)
{
    QQuickItem* const control = findVisibleItem(_rootItem, objectName);
    if (!control) {
        return false;
    }
    if (control->property("checkable").toBool()) {
        control->setProperty("checked", !control->property("checked").toBool());
    }
    return QMetaObject::invokeMethod(control, "clicked");
}

void JoystickSetupUITest::_calibrateReverseAndTrimAxes()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        Joystick* const joystick = _openJoystickPage(kAxesTab);
                        if (!joystick) {
                            return;
                        }
                        joystick->settings()->calibrated()->setRawValue(false);

                        // Full lock both ways with both pedals floored, then everything released. The value
                        // column shows each raw position once it is recorded.
                        QVERIFY(_click(QStringLiteral("joystickAxes_calibrate")));
                        _moveWheel(Joystick::AxisMin, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_0")), QStringLiteral("-32768"), TestTimeout::mediumMs());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_1")), QStringLiteral("-32768"), TestTimeout::mediumMs());
                        _moveWheel(Joystick::AxisMax, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_0")), QStringLiteral("32767"), TestTimeout::mediumMs());
                        _moveWheel(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_0")), QStringLiteral("0"), TestTimeout::mediumMs());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_2")), QStringLiteral("32767"), TestTimeout::mediumMs());
                        QVERIFY(_click(QStringLiteral("joystickAxes_finish")));

                        QTRY_VERIFY(joystick->settings()->calibrated()->rawValue().toBool());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_side_0")), QStringLiteral("Two-sided"), TestTimeout::mediumMs());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_side_1")), QStringLiteral("One-sided"), TestTimeout::mediumMs());
                        QVERIFY(verifyChecked(QStringLiteral("joystickAxes_reverse_1"), true, QStringLiteral("gas")));

                        // The value column shows calibrated percentages again
                        _moveWheel(Joystick::AxisMax, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_0")), QStringLiteral("100%"), TestTimeout::mediumMs());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_1")), QStringLiteral("100%"), TestTimeout::mediumMs());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_2")), QStringLiteral("0%"), TestTimeout::mediumMs());

                        // Reversing the steering by hand
                        QVERIFY(_click(QStringLiteral("joystickAxes_reverse_0")));
                        QTRY_VERIFY(joystick->getAxisCalibration(WheelJoystick::kSteeringAxis).reversed);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_value_0")), QStringLiteral("-100%"), TestTimeout::mediumMs());

                        // Trim steps by 1%, and Reset clears it
                        QVERIFY(_click(QStringLiteral("joystickAxes_trimUp_0")));
                        QVERIFY(_click(QStringLiteral("joystickAxes_trimUp_0")));
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_trim_0")), QStringLiteral("2%"), TestTimeout::mediumMs());
                        QVERIFY(qAbs(joystick->getAxisCalibration(WheelJoystick::kSteeringAxis).trim - 0.02f) < 0.0001f);
                        QVERIFY(_click(QStringLiteral("joystickAxes_trimDown_0")));
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_trim_0")), QStringLiteral("1%"), TestTimeout::mediumMs());
                        QVERIFY(_click(QStringLiteral("joystickAxes_trimReset_0")));
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_trim_0")), QStringLiteral("0%"), TestTimeout::mediumMs());
                        QCOMPARE(joystick->getAxisCalibration(WheelJoystick::kSteeringAxis).trim, 0.0f);

                        // Cancelling a new calibration keeps the one just made
                        QVERIFY(_click(QStringLiteral("joystickAxes_calibrate")));
                        QVERIFY(_click(QStringLiteral("joystickAxes_cancel")));
                        QTRY_VERIFY(!joystick->axisCalibrationActive());
                        QTRY_COMPARE_WITH_TIMEOUT(_text(QStringLiteral("joystickAxes_side_1")), QStringLiteral("One-sided"), TestTimeout::mediumMs());
                    });
}

void JoystickSetupUITest::_mixPedalsIntoThrottle()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        Joystick* const joystick = _openJoystickPage(kMixingTab);
                        if (!joystick) {
                            return;
                        }
                        _calibrate();
                        joystick->setAxisMixInputs(Joystick::throttleFunction, {});

                        // Throttle is the gas pedal minus the brake pedal
                        QVERIFY(_activate(QStringLiteral("joystickMixing_output"), Joystick::throttleFunction));
                        QVERIFY(_click(QStringLiteral("joystickMixing_addInput")));
                        QVERIFY(_click(QStringLiteral("joystickMixing_addInput")));
                        QVERIFY(_activate(QStringLiteral("joystickMixing_axis_0"), WheelJoystick::kGasAxis));
                        QVERIFY(_activate(QStringLiteral("joystickMixing_axis_1"), WheelJoystick::kBrakeAxis));
                        QVERIFY(_click(QStringLiteral("joystickMixing_invert_1")));

                        const auto inputs = [joystick]() { return joystick->axisMixInputs(Joystick::throttleFunction); };
                        QTRY_COMPARE(inputs().count(), 2);
                        QCOMPARE(inputs().at(0).toMap().value("axis").toInt(), WheelJoystick::kGasAxis);
                        QCOMPARE(inputs().at(1).toMap().value("axis").toInt(), WheelJoystick::kBrakeAxis);
                        QVERIFY(inputs().at(1).toMap().value("inverted").toBool());

                        // The output value follows the pedals
                        const QString outputValue = QStringLiteral("joystickMixing_outputValue");
                        _moveWheel(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(outputValue), QStringLiteral("Output value: 100%"), TestTimeout::mediumMs());
                        _moveWheel(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(outputValue), QStringLiteral("Output value: 0%"), TestTimeout::mediumMs());
                        _moveWheel(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalFloored);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(outputValue), QStringLiteral("Output value: -100%"), TestTimeout::mediumMs());

                        // Half the gas pedal's weight halves its share
                        QVERIFY(_enterText(QStringLiteral("joystickMixing_weight_0"), QStringLiteral("50")));
                        QTRY_COMPARE(inputs().at(0).toMap().value("weight").toDouble(), 0.5);
                        _moveWheel(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased);
                        QTRY_COMPARE_WITH_TIMEOUT(_text(outputValue), QStringLiteral("Output value: 50%"), TestTimeout::mediumMs());

                        // Removing the brake leaves only the gas pedal
                        QVERIFY(_click(QStringLiteral("joystickMixing_remove_1")));
                        QTRY_COMPARE(inputs().count(), 1);
                        QCOMPARE(inputs().at(0).toMap().value("axis").toInt(), WheelJoystick::kGasAxis);
                    });
}

void JoystickSetupUITest::_editCommands()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        Joystick* const joystick = _openJoystickPage(kButtonsTab);
                        if (!joystick) {
                            return;
                        }
                        JoystickManager* const manager = JoystickManager::instance();
                        manager->setCommandActions({});
                        const auto command = [manager]() { return manager->commandActions().value(0).toMap(); };

                        // A new command is a GET request
                        QVERIFY(_click(QStringLiteral("joystickCommands_add")));
                        QTRY_COMPARE(manager->commandActions().count(), 1);
                        QCOMPARE(command().value("name").toString(), QStringLiteral("Command 1"));
                        QCOMPARE(command().value("type").toString(), QStringLiteral("rest"));
                        QCOMPARE(command().value("method").toString(), QStringLiteral("GET"));

                        // Switching the car's lights on through the device's REST API
                        QVERIFY(_enterText(QStringLiteral("joystickCommands_name_0"), QStringLiteral("Lights")));
                        QTRY_COMPARE(command().value("name").toString(), QStringLiteral("Lights"));
                        QVERIFY(_activate(QStringLiteral("joystickCommands_method_0"), 2));
                        QTRY_COMPARE(command().value("method").toString(), QStringLiteral("PUT"));
                        QVERIFY(_enterText(QStringLiteral("joystickCommands_url_0"), QStringLiteral("https://192.168.4.1:8443/flash?state=on")));
                        QTRY_COMPARE(command().value("url").toString(), QStringLiteral("https://192.168.4.1:8443/flash?state=on"));
                        QVERIFY(_enterText(QStringLiteral("joystickCommands_headers_0"), QStringLiteral("Authorization: Bearer 3f9c2a7e\nX-Source: QGroundControl")));
                        QTRY_COMPARE(command().value("headers").toString(), QStringLiteral("Authorization: Bearer 3f9c2a7e\nX-Source: QGroundControl"));
                        QVERIFY(_enterText(QStringLiteral("joystickCommands_body_0"), QStringLiteral("{\"brightness\":80}")));
                        QTRY_COMPARE(command().value("body").toString(), QStringLiteral("{\"brightness\":80}"));
                        QVERIFY(_trigger(QStringLiteral("joystickCommands_insecure_0")));
                        QTRY_VERIFY(command().value("insecure").toBool());
                        QVERIFY(joystick->assignableActionTitles().contains(QStringLiteral("Command: Lights")));

                        // The same switch as a shell command line
                        QVERIFY(_activate(QStringLiteral("joystickCommands_type_0"), 1));
                        QTRY_COMPARE(command().value("type").toString(), QStringLiteral("shell"));
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("joystickCommands_command_0")));
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("joystickCommands_url_0"), 0));
                        QCOMPARE(findVisibleItem(_rootItem, QStringLiteral("joystickCommands_shellUnsupported_0"), 0) != nullptr, !JoystickManager::shellCommandsSupported());
                        const QString commandLine = QStringLiteral("curl -k -X PUT \"https://192.168.4.1:8443/flash?state=on\"");
                        QVERIFY(_enterText(QStringLiteral("joystickCommands_command_0"), commandLine));
                        QTRY_COMPARE(command().value("command").toString(), commandLine);

                        // Clearing a name or giving it another command's name keeps the command as it was
                        QVERIFY(_click(QStringLiteral("joystickCommands_add")));
                        QTRY_COMPARE(manager->commandActions().count(), 2);
                        const auto secondName = [manager]() { return manager->commandActions().value(1).toMap().value("name").toString(); };
                        QCOMPARE(secondName(), QStringLiteral("Command 1"));
                        for (const QString& rejectedName : {QStringLiteral("Lights"), QStringLiteral("  ")}) {
                            QVERIFY(_enterText(QStringLiteral("joystickCommands_name_1"), rejectedName));
                            QCOMPARE(manager->commandActions().count(), 2);
                            QCOMPARE(secondName(), QStringLiteral("Command 1"));
                            QCOMPARE(findVisibleItem(_rootItem, QStringLiteral("joystickCommands_name_1"))->property("text").toString(), QStringLiteral("Command 1"));
                        }
                        QVERIFY(_trigger(QStringLiteral("joystickCommands_remove_1")));
                        QTRY_COMPARE(manager->commandActions().count(), 1);

                        QVERIFY(_trigger(QStringLiteral("joystickCommands_remove_0")));
                        QTRY_VERIFY(manager->commandActions().isEmpty());
                        QVERIFY(!joystick->assignableActionTitles().contains(QStringLiteral("Command: Lights")));
                    });
}

void JoystickSetupUITest::_pageFitsWindow()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        if (!_openJoystickPage(kButtonsTab)) {
                            return;
                        }
                        _window->resize(1280, 800);
                        QTRY_COMPARE_WITH_TIMEOUT(_rootItem->width(), 1280., TestTimeout::shortMs());

                        QQuickItem* const flickable = findVisibleItem(_rootItem, kFlickable);
                        QVERIFY(flickable);
                        QQuickItem* const tabs = findVisibleItem(_rootItem, QStringLiteral("joystickSetup_tabs"));
                        QVERIFY(tabs);
                        // The first tab is visited again because a wide tab must not leave the page wide
                        for (const int tabIndex : {kButtonsTab, kAxesTab, kMixingTab, kSettingsTab, kButtonsTab}) {
                            tabs->setProperty("currentIndex", tabIndex);
                            QVERIFY(QQuickTest::qWaitForPolish(_window));
                            const qreal contentWidth = flickable->property("contentWidth").toReal();
                            QVERIFY2(contentWidth <= flickable->width() + 1,
                                     qPrintable(QStringLiteral("Tab %1: content width %2 exceeds page width %3").arg(tabIndex).arg(contentWidth).arg(flickable->width())));
                        }
                    });
}
