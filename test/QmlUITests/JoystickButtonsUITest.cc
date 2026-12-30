#include "JoystickButtonsUITest.h"

#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

#include "Joystick.h"
#include "JoystickConfigController.h"
#include "JoystickManager.h"
#include "JoystickManagerSettings.h"
#include "JoystickSettings.h"
#include "MockLink.h"
#include "SDLJoystick.h"
#include "SettingsManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(JoystickButtonsUITest)

void JoystickButtonsUITest::initTestCase()
{
    VehicleConfigUITestBase::initTestCase();
    QVERIFY(JoystickSDL::init());
}

void JoystickButtonsUITest::cleanup()
{
    VehicleConfigUITestBase::cleanup();
    _mockJoystick.reset();
    _refreshJoysticks();
}

void JoystickButtonsUITest::_refreshJoysticks()
{
    SDLJoystick::pumpEvents();
    QMetaObject::invokeMethod(JoystickManager::instance(), "_checkForAddedOrRemovedJoysticks", Qt::DirectConnection);
}

void JoystickButtonsUITest::_joystickPageTest()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        // Added once the vehicle is connected, so that its flight modes are offered without enabling the joystick
                        const QString joystickName = QStringLiteral("Action Dialog");
                        _mockJoystick.reset(MockJoystick::create(joystickName, 4, 8, 0));
                        QVERIFY(_mockJoystick);
                        _refreshJoysticks();
                        SettingsManager::instance()->joystickManagerSettings()->activeJoystickName()->setRawValue(joystickName);
                        Joystick* const joystick = JoystickManager::instance()->activeJoystick();
                        QVERIFY(joystick);
                        QCOMPARE(joystick->name(), joystickName);
                        QVERIFY(!vehicle->flightModes().isEmpty());
                        QVERIFY(joystick->assignableActionTitles().contains(vehicle->flightModes().constFirst()));

                        QVERIFY(openComponentPage(QStringLiteral("vehicleConfig_comp_Joystick")));
                        const auto tabSelected = [this](const QString& tabName) {
                            const QQuickItem* const tab = findItem(_window->contentItem(), tabName);
                            return tab && tab->property("checked").toBool();
                        };
                        QTRY_VERIFY_WITH_TIMEOUT(tabSelected(QStringLiteral("joystick_calibrationTab")), TestTimeout::mediumMs());

                        for (const QString& tabName : {QStringLiteral("joystick_settingsTab"), QStringLiteral("joystick_advancedTab"), QStringLiteral("joystick_calibrationTab")}) {
                            QVERIFY(clickButton(tabName));
                            QTRY_VERIFY_WITH_TIMEOUT(tabSelected(tabName), TestTimeout::mediumMs());
                        }

                        // An additional axis has a deadband field once it is turned on
                        const QString axisDeadband = QStringLiteral("joystick_additionalAxis1DeadbandPct");
                        const auto deadbandShown = [this](const QString& fieldName) {
                            const QQuickItem* const field = findItem(_window->contentItem(), fieldName);
                            return field && field->isVisible();
                        };
                        QVERIFY(deadbandShown(QStringLiteral("joystick_rollDeadbandPct")));
                        QVERIFY(!deadbandShown(axisDeadband));
                        joystick->settings()->enableAdditionalAxis1()->setRawValue(true);
                        QTRY_VERIFY_WITH_TIMEOUT(deadbandShown(axisDeadband), TestTimeout::mediumMs());

                        // Becoming calibrated leaves the tab alone, but the page then opens on the buttons
                        joystick->settings()->calibrated()->setRawValue(true);
                        QVERIFY(tabSelected(QStringLiteral("joystick_calibrationTab")));
                        QVERIFY(openComponentPage(QStringLiteral("vehicleConfig_comp_Radio")));
                        QVERIFY(openComponentPage(QStringLiteral("vehicleConfig_comp_Joystick")));
                        QTRY_VERIFY_WITH_TIMEOUT(tabSelected(QStringLiteral("joystick_buttonsTab")), TestTimeout::mediumMs());

                        const QString flickable = QStringLiteral("setupPage_flickable");
                        QVERIFY(clickButtonScrolled(QStringLiteral("joystickButtons_newActionButton"), flickable));
                        QVERIFY(waitForDialog(QStringLiteral("Select Action")));

                        for (const QString& action : joystick->assignableActionTitles()) {
                            const bool offered = findItem(_window->contentItem(), QStringLiteral("joystickActionDialog_") + action) != nullptr;
                            QVERIFY2(offered == (action != joystick->buttonActionNone()), qPrintable(action));
                        }

                        const QString action = QStringLiteral("Gimbal Look Forward");
                        QVERIFY(clickButtonScrolled(QStringLiteral("joystickActionDialog_") + action, QStringLiteral("popupDialog_flickable")));
                        QTRY_VERIFY_WITH_TIMEOUT(!dialogVisible(QStringLiteral("Select Action")), TestTimeout::mediumMs());
                        QVERIFY(verifyText(QStringLiteral("joystickButtons_newActionButton"), action, QStringLiteral("after selecting")));

                        QVERIFY(clickButtonScrolled(QStringLiteral("joystickButtons_addButton"), flickable));
                        QCOMPARE(joystick->getButtonAction(0), action);

                        // The assigned row changes its own button, not the action picked for the next Add
                        const QString changedAction = QStringLiteral("Trigger Camera");
                        QVERIFY(clickButtonScrolled(QStringLiteral("joystickButtons_actionButton"), flickable));
                        QVERIFY(waitForDialog(QStringLiteral("Select Action")));
                        QVERIFY(clickButtonScrolled(QStringLiteral("joystickActionDialog_") + changedAction, QStringLiteral("popupDialog_flickable")));
                        QTRY_COMPARE_WITH_TIMEOUT(joystick->getButtonAction(0), changedAction, TestTimeout::mediumMs());
                        QVERIFY(verifyText(QStringLiteral("joystickButtons_actionButton"), changedAction, QStringLiteral("after changing")));
                        QVERIFY(verifyText(QStringLiteral("joystickButtons_newActionButton"), action, QStringLiteral("after changing the assigned row")));

                        // The page offers to enable the joystick once it is calibrated
                        auto* const controller = _window->findChild<JoystickConfigController*>();
                        QVERIFY(controller);
                        emit controller->calibrationCompleted();
                        QVERIFY(waitForDialog(QStringLiteral("Enable Joystick")));
                        QVERIFY(clickButton(QStringLiteral("popupDialog_rejectButton")));
                        QTRY_VERIFY_WITH_TIMEOUT(!dialogVisible(QStringLiteral("Enable Joystick")), TestTimeout::mediumMs());
                    });
}
