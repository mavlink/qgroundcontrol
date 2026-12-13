#include "RebootToRomBootloaderUITest.h"

#include <QtCore/QPointer>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(RebootToRomBootloaderUITest, TestLabel::Integration, TestLabel::Network)

namespace {

const QString kRebootButton = QStringLiteral("firmware_rebootToRomBootloaderButton");
const QString kFlashBootloaderButton = QStringLiteral("firmware_flashBootloaderButton");
const QString kDialogTitle = QStringLiteral("Reboot to ROM Bootloader");

}  // namespace

void RebootToRomBootloaderUITest::_showVehicleActions()
{
    navigateToConfigureView();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(clickSidebarButton(QStringLiteral("vehicleConfig_firmwareButton")));
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("setupPage_advancedCheckBox"), 3000));
    QVERIFY(clickButton(QStringLiteral("setupPage_advancedCheckBox")));
    QVERIFY(findVisibleItem(_rootItem, kRebootButton, 3000));
}

void RebootToRomBootloaderUITest::_openConfirmDialog()
{
    QVERIFY(clickButton(kRebootButton));
    QVERIFY(waitForDialog(kDialogTitle));
}

void RebootToRomBootloaderUITest::_vehicleActionsFollowFirmware_data()
{
    QTest::addColumn<bool>("ardupilot");

    QTest::newRow("ArduPilot") << true;
    QTest::newRow("PX4") << false;
}

void RebootToRomBootloaderUITest::_vehicleActionsFollowFirmware()
{
    QFETCH(bool, ardupilot);
    if (ardupilot && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    runWithMockLink([ardupilot] { return ardupilot ? MockLink::startAPMArduCopterMockLink() : MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        _showVehicleActions();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(verifyEnabled(kRebootButton, true, QStringLiteral("disarmed")));
                        // Flashing the ChibiOS bootloader is ArduPilot only
                        QVERIFY(verifyVisibility(kFlashBootloaderButton, ardupilot, QStringLiteral("firmware")));
                    });
}

void RebootToRomBootloaderUITest::_buttonDisabledWhileArmed()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        _showVehicleActions();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(verifyEnabled(kRebootButton, true, QStringLiteral("disarmed")));

                        mockLink->setArmed(true);
                        QTRY_VERIFY(vehicle->armed());
                        QVERIFY(verifyEnabled(kRebootButton, false, QStringLiteral("armed")));

                        mockLink->setArmed(false);
                        QTRY_VERIFY(!vehicle->armed());
                        QVERIFY(verifyEnabled(kRebootButton, true, QStringLiteral("disarmed again")));
                    });
}

void RebootToRomBootloaderUITest::_rebootSentOnlyWhenConfirmed()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* /*vehicle*/) {
                        mockLink->setRebootToRomBootloaderResult(MAV_RESULT_ACCEPTED);
                        QSignalSpy spyReboot(mockLink, &MockLink::rebootShutdownCommandReceived);
                        QVERIFY(spyReboot.isValid());

                        _showVehicleActions();
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        _openConfirmDialog();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(rejectDialog());
                        QTRY_VERIFY(!dialogVisible(kDialogTitle));

                        _openConfirmDialog();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(acceptDialog());

                        // The accepted reboot closes the vehicle, so the single command is the confirmed one
                        QTRY_VERIFY_WITH_TIMEOUT(!MultiVehicleManager::instance()->activeVehicle(), TestTimeout::longMs());
                        QCOMPARE(spyReboot.count(), 1);
                        QCOMPARE(spyReboot.at(0).at(0).toInt(), static_cast<int>(REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER));
                    });
}

void RebootToRomBootloaderUITest::_vehicleGoneBeforeConfirmIsHarmless()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }

    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* /*vehicle*/) {
                        _showVehicleActions();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        _openConfirmDialog();
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        disconnectMockLink(mockLink);
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        // Accepting must not touch the vehicle which is gone: a QML error fails the test
                        QVERIFY(dialogVisible(kDialogTitle));
                        QVERIFY(acceptDialog());
                        QTRY_VERIFY(!dialogVisible(kDialogTitle));
                    });
}

void RebootToRomBootloaderUITest::_vehicleActionsReachableAfterFirmwareDialog()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        _showVehicleActions();
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        // The dialog shown when a board is plugged in resets the page's Advanced state
                        QQuickItem* const dialogFactory = findItem(_rootItem, QStringLiteral("firmware_selectDialogFactory"));
                        QVERIFY(dialogFactory);
                        QVERIFY(QMetaObject::invokeMethod(dialogFactory, "open", Q_ARG(QVariant, QVariant())));
                        QVERIFY(waitForDialog(QStringLiteral("Firmware Setup")));
                        QVERIFY(rejectDialog());
                        QTRY_VERIFY(!dialogVisible(QStringLiteral("Firmware Setup")));

                        QVERIFY(verifyVisibility(kRebootButton, false, QStringLiteral("after dialog")));
                        QVERIFY(clickButton(QStringLiteral("setupPage_advancedCheckBox")));
                        QVERIFY(findVisibleItem(_rootItem, kRebootButton, 3000));
                    });
}
