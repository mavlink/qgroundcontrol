#include "FirmwareUpgradeUITest.h"

#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "Bootloader.h"
#include "FirmwareCatalog.h"
#include "FirmwareImage.h"
#include "FirmwareUpgradeController.h"
#include "FirmwareUpgradeSettings.h"
#include "LinkManager.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "PX4FirmwareUpgradeThread.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

UT_REGISTER_TEST(FirmwareUpgradeUITest, TestLabel::Integration)

using Controller = FirmwareUpgradeController;

namespace {

constexpr int kFmuV6XBoardId = 53;
constexpr int kDefaultFirmwareArduPilot = 3;

const QString kPrimary = QStringLiteral("firmware_primaryButton");
const QString kBack = QStringLiteral("firmware_backButton");
const QString kCancelUpgrade = QStringLiteral("firmware_cancelButton");
const QString kFirmwareFlickable = QStringLiteral("firmware_flickable");
const QString kStableRelease = QStringLiteral("firmware_release_0");
const QString kDevelopmentRelease = QStringLiteral("firmware_release_2");

QVariantMap devicePort(const QString& name, const QString& boardName, int boardType)
{
    return {
        {"systemLocation", QStringLiteral("/dev/") + name}, {"portName", name}, {"description", boardName}, {"boardName", boardName}, {"boardType", boardType}, {"primary", true},
    };
}

}  // namespace

void FirmwareUpgradeUITest::_runOnPage(const std::function<void(FirmwareUpgradeController*)>& test)
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        navigateToConfigureView();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        QVERIFY(clickSidebarButton(QStringLiteral("vehicleConfig_firmwareButton")));
                        QVERIFY(findVisibleItem(_rootItem, kPrimary, 3000));
                        auto* const controller = _window->findChild<FirmwareUpgradeController*>(QStringLiteral("firmware_controller"));
                        QVERIFY(controller);
                        // The serial ports of this computer must not get into the test
                        controller->_threadController->disconnect(controller);
                        controller->_portsAvailable({});
                        // Nor must the firmware servers. A download which was dropped does not report its end.
                        connect(
                            controller, &FirmwareUpgradeController::flashStateChanged, controller,
                            [controller] {
                                if (controller->flashState() == Controller::FlashState::Downloading && controller->firmwareSource().startsWith(QStringLiteral("http"))) {
                                    controller->_abandonDownload();
                                }
                            },
                            Qt::QueuedConnection);
                        test(controller);
                    });
}

void FirmwareUpgradeUITest::_connectBoard(FirmwareUpgradeController* controller)
{
    controller->_portsAvailable({devicePort(QStringLiteral("ttyTest0"), QStringLiteral("PX4 FMU V6X"), QGCSerialPortInfo::BoardTypePixhawk)});
    QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("single device")));
    QVERIFY(clickButton(kPrimary));
    QCOMPARE(controller->flashState(), Controller::FlashState::WaitingForBootloader);
    controller->_foundBoard(false, QSerialPortInfo(), QGCSerialPortInfo::BoardTypePixhawk, QStringLiteral("PX4 FMU V6X"));
    controller->_foundBoardInfo(5, kFmuV6XBoardId, 1920 * 1024);
    QCOMPARE(controller->flashState(), Controller::FlashState::SelectingFirmware);
}

void FirmwareUpgradeUITest::_prepareFirmware(FirmwareUpgradeController* controller)
{
    QCOMPARE(controller->flashState(), Controller::FlashState::Downloading);
    controller->_abandonDownload();
    controller->_image = new FirmwareImage(controller);
    emit controller->preparedFirmwareChanged();
    controller->_setFlashState(Controller::FlashState::FirmwareReady);
}

bool FirmwareUpgradeUITest::_verifyTitle(const QString& callout, const QString& title)
{
    return verifyText(callout + QStringLiteral("Title"), title, callout);
}

void FirmwareUpgradeUITest::_devicesAreListed()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        const QString fc = QStringLiteral("firmware_port_ttyTest0");
        const QString radio = QStringLiteral("firmware_port_ttyTest1");
        const QString other = QStringLiteral("firmware_port_ttyTest2");
        const QVariantMap fcPort = devicePort(QStringLiteral("ttyTest0"), QStringLiteral("CubeOrange"), QGCSerialPortInfo::BoardTypePixhawk);
        const QVariantMap radioPort = devicePort(QStringLiteral("ttyTest1"), QStringLiteral("SiK Radio"), QGCSerialPortInfo::BoardTypeSiKRadio);
        const QVariantMap otherPort = devicePort(QStringLiteral("ttyTest2"), QString(), QGCSerialPortInfo::BoardTypeUnknown);

        QVERIFY(_verifyTitle(QStringLiteral("firmware_connectCallout"), QStringLiteral("Plug in your device")));
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("no device")));

        // A port which is not known to be a device is only shown on request, and never chosen by itself
        controller->_portsAvailable({otherPort});
        QVERIFY(verifyVisibility(other, false, QStringLiteral("hidden")));
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("other port only")));
        QVERIFY(clickButtonScrolled(QStringLiteral("firmware_otherPortsToggle"), kFirmwareFlickable));
        QVERIFY(clickButtonScrolled(other, kFirmwareFlickable));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("other port chosen")));

        // With several devices it is up to the user
        controller->_portsAvailable({fcPort, radioPort});
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("two devices")));
        QVERIFY(clickButtonScrolled(radio, kFirmwareFlickable));
        QVERIFY(verifyProperty(radio, "selected", true, QStringLiteral("clicked")));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("device chosen")));

        // The one which is left is chosen when the chosen one goes away
        controller->_portsAvailable({fcPort});
        QVERIFY(verifyProperty(fc, "selected", true, QStringLiteral("only one left")));

        // A board with two ports is one device
        QVariantMap secondPort = devicePort(QStringLiteral("ttyTest3"), QStringLiteral("CubeOrange"), QGCSerialPortInfo::BoardTypePixhawk);
        secondPort["primary"] = false;
        controller->_portsAvailable({});
        controller->_portsAvailable({fcPort, secondPort});
        QVERIFY(verifyProperty(fc, "selected", true, QStringLiteral("two ports")));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("two ports")));

        // Only a device which runs its firmware has to be plugged in again
        QVERIFY(clickButton(kPrimary));
        controller->_foundBoard(true, QSerialPortInfo(), QGCSerialPortInfo::BoardTypePixhawk, QStringLiteral("CubeOrange"));
        QVERIFY(_verifyTitle(QStringLiteral("firmware_connectCallout"), QStringLiteral("Unplug the device, then plug it back in")));
        controller->_boardGone();
        QVERIFY(_verifyTitle(QStringLiteral("firmware_connectCallout"), QStringLiteral("Looking for the device")));
        controller->_foundBoard(false, QSerialPortInfo(), QGCSerialPortInfo::BoardTypePixhawk, QStringLiteral("CubeOrange"));
        QVERIFY(_verifyTitle(QStringLiteral("firmware_connectCallout"), QStringLiteral("Connecting to the bootloader")));

        QVERIFY(clickButton(kCancelUpgrade));
        QCOMPARE(controller->flashState(), Controller::FlashState::Idle);
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("after cancel")));
    });
}

void FirmwareUpgradeUITest::_releaseIsInstalled()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        controller->_catalog->_px4StableVersion = QStringLiteral("v1.18.0");
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }

        // The actions on the connected vehicle belong to the first step
        QVERIFY(verifyVisibility(QStringLiteral("setupPage_advancedCheckBox"), false, QStringLiteral("choose step")));
        QVERIFY(verifyProperty(kStableRelease, "selected", true, QStringLiteral("default")));
        QVERIFY(clickButton(kPrimary));
        QVERIFY(controller->firmwareSource().contains(QStringLiteral("/stable/px4_fmu-v6x_default.px4")));
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("downloading")));
        _prepareFirmware(controller);

        // Nothing is written before the user has seen what will be
        QVERIFY(_verifyTitle(QStringLiteral("firmware_reviewCallout"), QStringLiteral("Ready to install")));
        QVERIFY(verifyVisibility(QStringLiteral("firmware_confirmCheckBox"), false, QStringLiteral("stable")));
        QVERIFY(verifyText(kPrimary, QStringLiteral("Install"), QStringLiteral("ready")));
        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->flashState(), Controller::FlashState::StartingFlash);
        QVERIFY(_verifyTitle(QStringLiteral("firmware_installCallout"), QStringLiteral("Installing PX4 v1.18.0")));
        QVERIFY(verifyVisibility(kPrimary, false, QStringLiteral("installing")));
        QVERIFY(verifyVisibility(kCancelUpgrade, false, QStringLiteral("installing")));
        controller->_eraseStarted();
        controller->_eraseComplete();
        QVERIFY(verifyVisibility(QStringLiteral("firmware_installProgress"), true, QStringLiteral("erasing")));
        controller->_enterFlashState(Controller::FlashState::Programming);
        QVERIFY(verifyVisibility(QStringLiteral("firmware_installProgress"), true, QStringLiteral("writing")));
        // Verifying only has progress to show if the bootloader reads the firmware back
        controller->_enterFlashState(Controller::FlashState::Verifying);
        QVERIFY(verifyVisibility(QStringLiteral("firmware_installProgress"), false, QStringLiteral("verifying by checksum")));
        controller->_updateProgress(1, 4);
        QVERIFY(verifyVisibility(QStringLiteral("firmware_installProgress"), true, QStringLiteral("verifying by reading back")));
        controller->_updateProgress(0, 4);
        // It fills up for a moment once the checksum was right, and the rest of the page waits for that
        controller->_enterFlashState(Controller::FlashState::Rebooting);
        controller->_flashComplete();
        QQuickItem* const verifiedBar = findVisibleItem(_rootItem, QStringLiteral("firmware_installProgress"), 0);
        QVERIFY(verifiedBar);
        QCOMPARE(verifiedBar->property("value").toDouble(), 1.0);
        QVERIFY(!findVisibleItem(_rootItem, kPrimary, 0));

        QVERIFY(_verifyTitle(QStringLiteral("firmware_installCallout"), QStringLiteral("PX4 v1.18.0 is installed")));
        QVERIFY(verifyText(kPrimary, QStringLiteral("Done"), QStringLiteral("complete")));
        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->flashState(), Controller::FlashState::Idle);
        QVERIFY(verifyVisibility(QStringLiteral("setupPage_advancedCheckBox"), true, QStringLiteral("connect step")));
    });
}

void FirmwareUpgradeUITest::_failureSaysWhatToDo_data()
{
    QTest::addColumn<bool>("erased");

    QTest::newRow("before erase") << false;
    QTest::newRow("while writing") << true;
}

void FirmwareUpgradeUITest::_failureSaysWhatToDo()
{
    QFETCH(bool, erased);

    _runOnPage([this, erased](FirmwareUpgradeController* controller) {
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(clickButton(kPrimary));
        _prepareFirmware(controller);
        QVERIFY(clickButton(kPrimary));
        if (erased) {
            controller->_enterFlashState(Controller::FlashState::Programming);
        }
        controller->_error(QStringLiteral("Cable trouble"));

        QVERIFY(_verifyTitle(QStringLiteral("firmware_installCallout"), QStringLiteral("Installation failed")));
        QQuickItem* const text = findVisibleItem(_rootItem, QStringLiteral("firmware_installCalloutText"));
        QVERIFY(text);
        QVERIFY(text->property("text").toString().contains(QStringLiteral("Cable trouble")));
        QCOMPARE(text->property("text").toString().contains(QStringLiteral("was erased")), erased);
        QCOMPARE(text->property("text").toString().contains(QStringLiteral("was not changed")), !erased);
        QVERIFY(findVisibleItemScrolled(QStringLiteral("firmware_logText"), kFirmwareFlickable));

        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->flashState(), Controller::FlashState::Idle);
    });
}

void FirmwareUpgradeUITest::_developmentBuildNeedsConfirmation()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(clickButtonScrolled(kDevelopmentRelease, kFirmwareFlickable));
        QVERIFY(clickButton(kPrimary));
        QVERIFY(controller->firmwareSource().contains(QStringLiteral("/master/")));
        _prepareFirmware(controller);

        QVERIFY(_verifyTitle(QStringLiteral("firmware_testBuildCallout"), QStringLiteral("Not flight tested")));
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("not confirmed")));
        QVERIFY(clickButtonScrolled(QStringLiteral("firmware_confirmCheckBox"), kFirmwareFlickable));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("confirmed")));

        // The confirmation is for this time only
        QVERIFY(clickButton(kBack));
        QCOMPARE(controller->flashState(), Controller::FlashState::SelectingFirmware);
        QVERIFY(verifyProperty(kDevelopmentRelease, "selected", true, QStringLiteral("after Back")));
        QVERIFY(clickButton(kPrimary));
        _prepareFirmware(controller);
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("second time")));
    });
}

void FirmwareUpgradeUITest::_sharedBoardIdNeedsChoice()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    _runOnPage([this](FirmwareUpgradeController* controller) {
        SettingsManager::instance()->firmwareUpgradeSettings()->defaultFirmwareType()->setRawValue(kDefaultFirmwareArduPilot);
        SettingsManager::instance()->firmwareUpgradeSettings()->apmVehicleType()->setRawValue(Controller::CopterFirmware);
        // The builds with and without bdshot have the same name
        for (const QString& platform : {QStringLiteral("Board-bdshot"), QStringLiteral("Board")}) {
            controller->_catalog->_arduPilotEntries.append({
                .stack = Controller::AutoPilotStackAPM,
                .vehicleType = Controller::CopterFirmware,
                .boardId = kFmuV6XBoardId,
                .boardName = QStringLiteral("My Board"),
                .platform = platform,
                .version = QStringLiteral("4.7.3"),
                .url = QStringLiteral("http://127.0.0.1/") + platform,
            });
        }
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }

        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("board not chosen")));
        QQuickItem* const combo = findVisibleItemScrolled(QStringLiteral("firmware_boardCombo"), kFirmwareFlickable);
        QVERIFY(combo);
        QCOMPARE(combo->property("currentIndex").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2)));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("board chosen")));

        // The list is built again when the catalog changes, and still has to show the choice
        emit controller->_catalog->arduPilotManifestChanged();
        QCOMPARE(combo->property("currentIndex").toInt(), 2);
        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 0)));
        QVERIFY(verifyEnabled(kPrimary, false, QStringLiteral("choice withdrawn")));
        QCOMPARE(combo->property("currentIndex").toInt(), 0);

        QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, 2)));
        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->firmwareSource(), QStringLiteral("http://127.0.0.1/Board"));
    });
}

void FirmwareUpgradeUITest::_releaseNotesFollowVersion()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        const QString panel = QStringLiteral("firmware_releaseNotes");
        const QString text = QStringLiteral("firmware_releaseNotesText");
        const QString link = QStringLiteral("firmware_fullNotesLink");
        FirmwareCatalog* const catalog = controller->_catalog;
        catalog->_px4StableVersion = QStringLiteral("v1.18.0");
        catalog->_px4BetaVersion = QStringLiteral("v1.19.0-beta1");
        catalog->_px4Notes.insert(QStringLiteral("v1.18.0"), QStringLiteral("## Stable notes"));
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(findVisibleItemScrolled(panel, kFirmwareFlickable));
        QQuickItem* const notes = findVisibleItem(_rootItem, text);
        QVERIFY(notes);
        const auto notesText = [notes] { return notes->property("text").toString(); };
        QVERIFY(notesText().contains(QStringLiteral("Stable notes")));
        QVERIFY(verifyVisibility(link, true, QStringLiteral("stable")));

        // Notes which are missing don't keep the user from installing
        QVERIFY(clickButtonScrolled(QStringLiteral("firmware_release_1"), kFirmwareFlickable));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("no notes")));
        QVERIFY(notesText().startsWith(QStringLiteral("There are no release notes")));

        // They show up when they arrive late
        catalog->_px4Notes.insert(QStringLiteral("v1.19.0-beta1"), QStringLiteral("Beta notes"));
        emit catalog->px4VersionsChanged();
        QVERIFY(notesText().contains(QStringLiteral("Beta notes")));

        QVERIFY(clickButtonScrolled(kDevelopmentRelease, kFirmwareFlickable));
        QVERIFY(verifyVisibility(link, false, QStringLiteral("development")));
        QVERIFY(notesText().startsWith(QStringLiteral("Development builds")));

        QQuickItem* const source = findVisibleItemScrolled(QStringLiteral("firmware_sourceBar"), kFirmwareFlickable);
        QVERIFY(source);
        QVERIFY(QMetaObject::invokeMethod(source, "activated", Q_ARG(int, 1)));
        QVERIFY(verifyVisibility(panel, false, QStringLiteral("local file")));
    });
}

void FirmwareUpgradeUITest::_rejectedFileCanBeReplaced()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QByteArray image(64, 'x');
    const QJsonObject json{
        {"board_id", kFmuV6XBoardId + 1},
        {"image_size", image.size()},
        // Without the size which qCompress puts in front
        {"image", QString::fromLatin1(qCompress(image).mid(4).toBase64())},
    };
    QFile file(tempDir.filePath(QStringLiteral("other.px4")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(json).toJson());
    file.close();

    _runOnPage([this, &file](FirmwareUpgradeController* controller) {
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        controller->prepareFirmware(file.fileName());
        QVERIFY(_verifyTitle(QStringLiteral("firmware_reviewCallout"), QStringLiteral("This firmware cannot be installed")));
        QVERIFY(verifyText(kPrimary, QStringLiteral("Choose other firmware"), QStringLiteral("wrong board")));
        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->flashState(), Controller::FlashState::SelectingFirmware);
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("choosing again")));
    });
}

void FirmwareUpgradeUITest::_updateBlocksNavigation()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        const QString parameters = QStringLiteral("vehicleConfig_parametersButton");
        const QPointer<FirmwareUpgradeController> page = controller;
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }

        // The board would stay in its bootloader
        QVERIFY(clickSidebarButton(parameters));
        QVERIFY(page);
        QVERIFY(verifyVisibility(kPrimary, true, QStringLiteral("updating")));

        QVERIFY(clickButton(kCancelUpgrade));
        QVERIFY(clickSidebarButton(parameters));
        QVERIFY(verifyVisibility(kPrimary, false, QStringLiteral("cancelled")));
    });
}

void FirmwareUpgradeUITest::_messageClosesDuringUpdate()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }

        // It covers the Cancel button, so the user would be stuck
        const QString title = QStringLiteral("Test message");
        QVariant result;
        QVERIFY(QMetaObject::invokeMethod(_window, "_showMessageDialog", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, title), Q_ARG(QVariant, QStringLiteral("Text"))));
        QVERIFY(waitForDialog(title));
        QVERIFY(acceptDialog());
        QTRY_VERIFY_WITH_TIMEOUT(!dialogVisible(title), TestTimeout::shortMs());
        QCOMPARE(controller->flashState(), Controller::FlashState::SelectingFirmware);
    });
}

void FirmwareUpgradeUITest::_closingAppDuringUpdateAsks()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        const QString title = QStringLiteral("Operation In Progress");
        const QString nextTitle = QStringLiteral("Active Vehicle Connections");
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }

        QVERIFY(!_window->close());
        QVERIFY(waitForDialog(title));
        QVERIFY(rejectDialog());
        QVERIFY(_window->isVisible());
        QVERIFY(!dialogVisible(nextTitle));
        QCOMPARE(controller->flashState(), Controller::FlashState::SelectingFirmware);

        // Accepting goes on to the next check
        QVERIFY(!_window->close());
        QVERIFY(waitForDialog(title));
        QVERIFY(acceptDialog());
        QVERIFY(waitForDialog(nextTitle));
        QVERIFY(rejectDialog());
        QVERIFY(_window->isVisible());
    });
}

void FirmwareUpgradeUITest::_selectingPageAgainKeepsIt()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        const QPointer<FirmwareUpgradeController> page = controller;
        QVERIFY(LinkManager::instance()->connectionsSuspended());

        QVERIFY(clickSidebarButton(QStringLiteral("vehicleConfig_firmwareButton")));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(page);
        QVERIFY(LinkManager::instance()->connectionsSuspended());
    });
}

void FirmwareUpgradeUITest::_cancelRestoresAutoDisconnect()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        const VehicleLinkManager* const linkManager = MultiVehicleManager::instance()->activeVehicle()->vehicleLinkManager();
        QVERIFY(!linkManager->property("autoDisconnect").toBool());
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(linkManager->property("autoDisconnect").toBool());

        QVERIFY(clickButton(kCancelUpgrade));
        QVERIFY(!linkManager->property("autoDisconnect").toBool());
    });
}

void FirmwareUpgradeUITest::_failedUpdateFindsNewPort()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(clickButton(kPrimary));
        _prepareFirmware(controller);
        QVERIFY(clickButton(kPrimary));
        // The bootloader has a port of its own, which stays the same after the failure
        controller->_portsAvailable({devicePort(QStringLiteral("ttyTest1"), QStringLiteral("PX4 BL FMU V6X"), QGCSerialPortInfo::BoardTypePixhawk)});
        controller->_enterFlashState(Controller::FlashState::Programming);
        controller->_error(QStringLiteral("Cable trouble"));

        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->flashState(), Controller::FlashState::Idle);
        QVERIFY(verifyProperty(QStringLiteral("firmware_port_ttyTest1"), "selected", true, QStringLiteral("after failure")));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("after failure")));
    });
}

void FirmwareUpgradeUITest::_cancelResetsChoice()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(clickButtonScrolled(kDevelopmentRelease, kFirmwareFlickable));
        QVERIFY(clickButton(kCancelUpgrade));
        QVERIFY(!controller->flashActive());
        QVERIFY(!controller->boardConnected());

        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        QVERIFY(verifyProperty(kStableRelease, "selected", true, QStringLiteral("after Cancel")));
    });
}

void FirmwareUpgradeUITest::_radioSkipsChoose()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        controller->_portsAvailable({devicePort(QStringLiteral("ttyTest0"), QStringLiteral("SiK Radio"), QGCSerialPortInfo::BoardTypeSiKRadio)});
        QVERIFY(clickButton(kPrimary));
        controller->_foundBoard(false, QSerialPortInfo(), QGCSerialPortInfo::BoardTypeSiKRadio, QStringLiteral("SiK Radio"));
        controller->_foundBoardInfo(1, Bootloader::boardIDSiKRadio1000, 0);
        _prepareFirmware(controller);

        QVERIFY(_verifyTitle(QStringLiteral("firmware_reviewCallout"), QStringLiteral("Ready to install")));
        QVERIFY(verifyVisibility(kBack, false, QStringLiteral("radio")));
        QVERIFY(verifyVisibility(QStringLiteral("firmware_changeFirmware"), false, QStringLiteral("radio")));
        QVERIFY(verifyEnabled(kPrimary, true, QStringLiteral("radio")));
    });
}

void FirmwareUpgradeUITest::_unknownRadioSaysWhy()
{
    _runOnPage([this](FirmwareUpgradeController* controller) {
        controller->_portsAvailable({devicePort(QStringLiteral("ttyTest0"), QStringLiteral("SiK Radio"), QGCSerialPortInfo::BoardTypeSiKRadio)});
        QVERIFY(clickButton(kPrimary));
        controller->_foundBoard(false, QSerialPortInfo(), QGCSerialPortInfo::BoardTypeSiKRadio, QStringLiteral("SiK Radio"));
        controller->_foundBoardInfo(1, Bootloader::boardIDSiKRadio1000 + 1, 0);

        QVERIFY(_verifyTitle(QStringLiteral("firmware_chooseFailedCallout"), QStringLiteral("This device cannot be updated")));
        QVERIFY(verifyVisibility(QStringLiteral("firmware_sourceBar"), false, QStringLiteral("nothing to choose")));
        QVERIFY(verifyText(kPrimary, QStringLiteral("Start over"), QStringLiteral("unknown radio")));
        QVERIFY(clickButton(kPrimary));
        QCOMPARE(controller->flashState(), Controller::FlashState::Idle);
    });
}

void FirmwareUpgradeUITest::_otherFileVersionIsShown()
{
    const QByteArray image(64, 'x');
    const QJsonObject json{
        {"board_id", kFmuV6XBoardId},
        {"git_identity", "v1.18.0"},
        {"image_size", image.size()},
        // Without the size which qCompress puts in front
        {"image", QString::fromLatin1(qCompress(image).mid(4).toBase64())},
    };
    QTemporaryDir tempDir;
    QFile file(tempDir.filePath(QStringLiteral("test.px4")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(json).toJson());
    file.close();

    _runOnPage([this, &file](FirmwareUpgradeController* controller) {
        controller->_catalog->_px4StableVersion = QStringLiteral("v1.18.0");
        controller->_catalog->_px4BetaVersion = QStringLiteral("v1.18.0-rc3");
        _connectBoard(controller);
        if (QTest::currentTestFailed()) {
            return;
        }
        // The server has put the release into its beta folder, whose version is part of the name of the beta
        for (const auto& [release, title] : {std::pair{QStringLiteral("firmware_release_1"), QStringLiteral("Installing PX4 v1.18.0-rc3 (file is v1.18.0)")},
                                             std::pair{kStableRelease, QStringLiteral("Installing PX4 v1.18.0")}}) {
            QVERIFY(clickButtonScrolled(release, kFirmwareFlickable));
            QVERIFY(clickButton(kPrimary));
            controller->_abandonDownload();
            controller->_firmwareDownloadComplete(true, file.fileName(), QString());
            QCOMPARE(controller->flashState(), Controller::FlashState::FirmwareReady);
            QVERIFY(clickButton(kPrimary));
            QVERIFY(_verifyTitle(QStringLiteral("firmware_installCallout"), title));
            controller->_error(QStringLiteral("stop"));
            QVERIFY(clickButton(kPrimary));
            _connectBoard(controller);
            if (QTest::currentTestFailed()) {
                return;
            }
        }
    });
}
