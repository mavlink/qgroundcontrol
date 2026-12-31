#include "FirmwareUpgradeControllerTest.h"

#include <algorithm>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "Bootloader.h"
#include "Fact.h"
#include "FileFixtures.h"
#include "FirmwareCatalog.h"
#include "FirmwareImage.h"
#include "FirmwarePluginManager.h"
#include "FirmwareUpgradeController.h"
#include "LinkManager.h"
#include "PX4FirmwareUpgradeThread.h"
#include "ParameterManager.h"

using FlashState = FirmwareUpgradeController::FlashState;

namespace {

constexpr int kTestBoardId = 53;

QByteArray px4FirmwareFile(int boardId, const QByteArray& image, const QString& identity)
{
    const QJsonObject json{
        {"board_id", boardId},
        {"git_identity", identity},
        {"image_size", image.size()},
        // Without the size which qCompress puts in front
        {"image", QString::fromLatin1(qCompress(image).mid(4).toBase64())},
    };
    return QJsonDocument(json).toJson();
}

int countMessages(const QSignalSpy& spy, const QString& text)
{
    return std::ranges::count_if(spy, [&text](const QList<QVariant>& arguments) { return arguments.first().toString().contains(text); });
}

}  // namespace

void FirmwareUpgradeControllerTest::_binImageSizeMustBeMultipleOf4()
{
    FirmwareImage image;
    QSignalSpy statusSpy(&image, &FirmwareImage::statusMessage);

    // The bootloader would reject the final 2-byte chunk after the board was erased
    QVERIFY(!image.load(writeTempFile(QStringLiteral("unaligned.bin"), QByteArray(70, '\xff')), 0));
    QCOMPARE(statusSpy.size(), 1);
    QVERIFY(statusSpy.first().first().toString().contains(QStringLiteral("multiple of 4")));
    QCOMPARE(image.imageSize(), 0U);

    QVERIFY(image.load(writeTempFile(QStringLiteral("aligned.bin"), QByteArray(72, '\xff')), 0));
    QCOMPARE(image.imageSize(), 72U);
    QCOMPARE(statusSpy.size(), 1);
}

void FirmwareUpgradeControllerTest::_emptyFirmwareUrlCancelsUpgrade()
{
    FirmwareUpgradeController controller;
    controller._bootloaderFound = true;
    QSignalSpy errorSpy(&controller, &FirmwareUpgradeController::error);
    QSignalSpy messageSpy(&controller, &FirmwareUpgradeController::statusMessage);

    controller.prepareFirmware(QString());

    QCOMPARE(errorSpy.size(), 1);
    QCOMPARE(countMessages(messageSpy, QStringLiteral("No firmware file selected")), 1);
    QCOMPARE(countMessages(messageSpy, QStringLiteral("Upgrade cancelled")), 1);
}

void FirmwareUpgradeControllerTest::_radioSkipsFirmwareChoice()
{
    FirmwareUpgradeController controller;
    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._boardType = QGCSerialPortInfo::BoardTypeSiKRadio;

    // There is no firmware for a radio which is not known
    controller._foundBoardInfo(1, kTestBoardId, 0);
    QCOMPARE(controller.failedState(), FlashState::SelectingFirmware);
    QVERIFY(!controller.boardConnected());

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(1, Bootloader::boardIDSiKRadio1000, 0);
    QCOMPARE(controller.flashState(), FlashState::Downloading);
    QVERIFY(controller.firmwareSource().endsWith(QStringLiteral("radio~hm_trp.ihx")));
    controller.cancel();
}

void FirmwareUpgradeControllerTest::_flashPortSuspendsConnectionsAgain()
{
    FirmwareUpgradeController controller;

    controller.flashPort(QStringLiteral("noSuchPort"));
    QVERIFY(LinkManager::instance()->connectionsSuspended());
    controller._flashComplete();
    QCOMPARE(controller.flashState(), FlashState::Complete);
    QVERIFY(!LinkManager::instance()->connectionsSuspended());

    controller.flashPort(QStringLiteral("noSuchPort"));
    QCOMPARE(controller.flashState(), FlashState::WaitingForBootloader);
    QVERIFY(LinkManager::instance()->connectionsSuspended());
}

void FirmwareUpgradeControllerTest::_failedFirmwareKeepsBoard()
{
    const QString wrongPath = writeTempFile(QStringLiteral("wrong.px4"), px4FirmwareFile(kTestBoardId + 1, QByteArray(64, 'x'), QString()));
    const QString rightPath = writeTempFile(QStringLiteral("right.px4"), px4FirmwareFile(kTestBoardId, QByteArray(64, 'x'), QString()));
    FirmwareUpgradeController controller;

    // Without a board there is nothing to check the file against
    controller.prepareFirmware(rightPath);
    QCOMPARE(controller.flashState(), FlashState::Idle);

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);
    controller.prepareFirmware(wrongPath);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::Failed, TestTimeout::mediumMs());
    QCOMPARE(controller.failedState(), FlashState::CheckingFirmware);
    QVERIFY(controller.boardConnected());
    QVERIFY(LinkManager::instance()->connectionsSuspended());

    controller.chooseFirmware();
    QCOMPARE(controller.flashState(), FlashState::SelectingFirmware);
    QVERIFY(controller.errorString().isEmpty());
    controller.prepareFirmware(rightPath);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::FirmwareReady, TestTimeout::mediumMs());

    controller.chooseFirmware();
    QCOMPARE(controller.flashState(), FlashState::SelectingFirmware);
    QCOMPARE(controller.preparedFirmwareSize(), 0U);

    // Cancelling after a failure releases the board
    controller.prepareFirmware(wrongPath);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::Failed, TestTimeout::mediumMs());
    controller.cancel();
    QCOMPARE(controller.flashState(), FlashState::Idle);
    QVERIFY(!controller.boardConnected());
}

void FirmwareUpgradeControllerTest::_releasesFollowStack()
{
    FirmwareUpgradeController controller;
    controller._singleFirmwareMode = false;
    controller._catalog->_px4StableVersion = QStringLiteral("v1.18.0");
    controller._catalog->_px4BetaVersion = QStringLiteral("v1.18.0-rc3");
    for (const QString& name : {QStringLiteral("BoardA"), QStringLiteral("BoardB")}) {
        controller._catalog->_arduPilotEntries.append({
            .stack = FirmwareUpgradeController::AutoPilotStackAPM,
            .vehicleType = FirmwareUpgradeController::CopterFirmware,
            .boardId = kTestBoardId,
            .boardName = name,
            .version = QStringLiteral("4.7.3"),
            .url = QStringLiteral("http://example.com/") + name,
            .bootloaderNames = {name + QStringLiteral("-BL")},
        });
    }
    controller.flashPort(QStringLiteral("noSuchPort"));
    bool px4WhenChoosing = false;
    bool arduPilotWhenChoosing = false;
    connect(&controller, &FirmwareUpgradeController::flashStateChanged, this, [&] {
        px4WhenChoosing = controller._px4Available;
        arduPilotWhenChoosing = controller._arduPilotAvailable;
    });
    controller._foundBoardInfo(5, kTestBoardId, 0);
    QCOMPARE(controller.flashState(), FlashState::SelectingFirmware);
    const auto supported = FirmwarePluginManager::instance()->supportedFirmwareClasses();
    QCOMPARE(px4WhenChoosing, supported.contains(QGCMAVLink::FirmwareClassPX4));
    QCOMPARE(arduPilotWhenChoosing, supported.contains(QGCMAVLink::FirmwareClassArduPilot));
    const auto release = [&controller](FirmwareUpgradeController::FirmwareBuildType_t buildType) { return controller._releases.at(buildType).toMap(); };
    const auto builds = [&release](FirmwareUpgradeController::FirmwareBuildType_t buildType) { return release(buildType).value("builds").toList(); };

    QCOMPARE(controller._releases.size(), px4WhenChoosing ? 3 : 0);
    if (px4WhenChoosing) {
        QCOMPARE(builds(FirmwareUpgradeController::StableFirmware).first().toMap().value("version").toString(), QStringLiteral("v1.18.0"));
        QCOMPARE(release(FirmwareUpgradeController::StableFirmware).value("bestBuild").toInt(), 0);
        QVERIFY(builds(FirmwareUpgradeController::BetaFirmware).first().toMap().value("olderThanStable").toBool());
        QVERIFY(builds(FirmwareUpgradeController::DeveloperFirmware).first().toMap().value("version").toString().isEmpty());
    }

    controller.setSelectedStack(FirmwareUpgradeController::AutoPilotStackAPM);
    QCOMPARE(controller._releases.size(), arduPilotWhenChoosing ? 3 : 0);
    if (arduPilotWhenChoosing) {
        QCOMPARE(builds(FirmwareUpgradeController::StableFirmware).size(), 2);
        // Nothing tells which of the boards it is
        QCOMPARE(release(FirmwareUpgradeController::StableFirmware).value("bestBuild").toInt(), -1);
        QVERIFY(builds(FirmwareUpgradeController::BetaFirmware).isEmpty());
    }
}

void FirmwareUpgradeControllerTest::_sharedNamesShowPlatform()
{
    FirmwareUpgradeController controller;
    controller._apmVehicleTypeSetting->setRawValue(FirmwareUpgradeController::CopterFirmware);
    for (const QStringList& board : {QStringList{"PixRacer", "Pixracer-bdshot"}, QStringList{"PixRacer", "Pixracer"}, QStringList{"Other", "other"}}) {
        controller._catalog->_arduPilotEntries.append({
            .stack = FirmwareUpgradeController::AutoPilotStackAPM,
            .vehicleType = FirmwareUpgradeController::CopterFirmware,
            .boardId = kTestBoardId,
            .boardName = board.first(),
            .platform = board.last(),
        });
    }
    controller._bootloaderBoardID = kTestBoardId;
    controller._selectedStack = FirmwareUpgradeController::AutoPilotStackAPM;

    const QVariantList builds = controller._release(FirmwareUpgradeController::StableFirmware).value("builds").toList();

    QCOMPARE(builds.size(), 3);
    QCOMPARE(builds.at(0).toMap().value("name").toString(), QStringLiteral("PixRacer (Pixracer-bdshot)"));
    QCOMPARE(builds.at(1).toMap().value("name").toString(), QStringLiteral("PixRacer (Pixracer)"));
    QCOMPARE(builds.at(1).toMap().value("platform").toString(), QStringLiteral("Pixracer"));
    QCOMPARE(builds.at(2).toMap().value("name").toString(), QStringLiteral("Other"));
}

void FirmwareUpgradeControllerTest::_radioFirmwareNeedsRadio()
{
    const QString path = writeTempFile(QStringLiteral("radio.ihx"), QByteArray(":0400000001020304F2\n:00000001FF\n"));
    FirmwareUpgradeController controller;
    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);

    controller.prepareFirmware(path);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::Failed, TestTimeout::mediumMs());

    QCOMPARE(controller.failedState(), FlashState::CheckingFirmware);
    QVERIFY2(controller.errorString().contains(QStringLiteral("SiK radio")), qPrintable(controller.errorString()));
    QVERIFY(controller.boardConnected());
}

void FirmwareUpgradeControllerTest::_portsReportedWhenChanged()
{
    FirmwareUpgradeController controller;
    QSignalSpy portsSpy(&controller, &FirmwareUpgradeController::availablePortsChanged);
    const QVariantList ports{QVariantMap{{"systemLocation", "/dev/a"}}};

    controller._portsAvailable(ports);
    controller._portsAvailable(ports);
    QCOMPARE(portsSpy.size(), 1);
    controller._portsAvailable({});
    QCOMPARE(portsSpy.size(), 2);
}

void FirmwareUpgradeControllerTest::_singleFirmwareModeUsesItsUrl()
{
    FirmwareUpgradeController controller;
    controller._singleFirmwareURL = QStringLiteral("http://example.com/single.px4");
    controller._singleFirmwareMode = true;

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);

    QCOMPARE(controller._releases.size(), 1);
    const QVariantMap release = controller._releases.first().toMap();
    QCOMPARE(release.value("buildType").toInt(), static_cast<int>(FirmwareUpgradeController::StableFirmware));
    QCOMPARE(release.value("bestBuild").toInt(), 0);
    QCOMPARE(release.value("builds").toList().first().toMap().value("url").toString(), controller._singleFirmwareURL);
}

void FirmwareUpgradeControllerTest::_flashStatesFollowWorker()
{
    const QString firmwarePath = writeTempFile(QStringLiteral("test.px4"), px4FirmwareFile(kTestBoardId, QByteArray(64, 'x'), QStringLiteral("v1.18.0")));
    FirmwareUpgradeController controller;
    QList<FlashState> states;
    connect(&controller, &FirmwareUpgradeController::flashStateChanged, this, [&] { states.append(controller.flashState()); });
    QSignalSpy workerErrorSpy(controller._threadController, &PX4FirmwareUpgradeThreadController::error);
    QSignalSpy errorSpy(&controller, &FirmwareUpgradeController::error);

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);
    controller.prepareFirmware(firmwarePath);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::FirmwareReady, TestTimeout::mediumMs());
    QCOMPARE(controller.firmwareSource(), firmwarePath);
    QCOMPARE(controller.preparedFirmwareIdentity(), QStringLiteral("v1.18.0"));
    QCOMPARE(controller.preparedFirmwareVersion(), QStringLiteral("v1.18.0"));
    QCOMPARE(controller.preparedFirmwareSize(), 64U);
    QVERIFY(controller.cancellable());

    // There is no bootloader, so the signals stand in for the worker thread. Its own error arrives after the end.
    controller.flashPreparedFirmware();
    QVERIFY(!controller.cancellable());
    controller.cancel();
    emit controller._threadController->eraseStarted();
    emit controller._threadController->eraseComplete();
    emit controller._threadController->programStarted();
    emit controller._threadController->updateProgress(1, 4);
    QCOMPARE(controller.progress(), 0.25);
    emit controller._threadController->verifyStarted();
    QCOMPARE(controller.progress(), 0.0);
    emit controller._threadController->rebootStarted();
    emit controller._threadController->flashComplete();

    const QList<FlashState> expectedStates{
        FlashState::WaitingForBootloader,
        FlashState::SelectingFirmware,
        FlashState::Downloading,
        FlashState::CheckingFirmware,
        FlashState::FirmwareReady,
        FlashState::StartingFlash,
        FlashState::Erasing,
        FlashState::Programming,
        FlashState::Verifying,
        FlashState::Rebooting,
        FlashState::Complete,
    };
    QCOMPARE(states, expectedStates);
    QVERIFY(!controller.flashActive());

    QVERIFY_SIGNAL_COUNT_WAIT(workerErrorSpy, 1, TestTimeout::mediumMs());
    QCOMPARE(controller.flashState(), FlashState::Complete);
    QCOMPARE(errorSpy.size(), 0);
}

void FirmwareUpgradeControllerTest::_failedFlashReportsStateAndReason()
{
    const QString firmwarePath = writeTempFile(QStringLiteral("test.px4"), px4FirmwareFile(kTestBoardId, QByteArray(64, 'x'), QString()));
    FirmwareUpgradeController controller;
    QSignalSpy errorSpy(&controller, &FirmwareUpgradeController::error);

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);
    controller.prepareFirmware(firmwarePath);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::FirmwareReady, TestTimeout::mediumMs());
    controller.flashPreparedFirmware();
    QVERIFY_SIGNAL_COUNT_WAIT(errorSpy, 1, TestTimeout::mediumMs());

    QCOMPARE(controller.flashState(), FlashState::Failed);
    QCOMPARE(controller.failedState(), FlashState::StartingFlash);
    QVERIFY2(controller.errorString().contains(QStringLiteral("Bootloader not found")), qPrintable(controller.errorString()));
    QCOMPARE(controller.preparedFirmwareSize(), 0U);
    QVERIFY(!controller.boardConnected());
    QVERIFY(!LinkManager::instance()->connectionsSuspended());

    controller.flashPort(QStringLiteral("noSuchPort"));
    QCOMPARE(controller.failedState(), FlashState::Idle);
    QVERIFY(controller.errorString().isEmpty());
}

void FirmwareUpgradeControllerTest::_cancelIsNotFailure()
{
    const QString firmwarePath = writeTempFile(QStringLiteral("test.bin"), QByteArray(8, '\xff'));
    FirmwareUpgradeController controller;
    QSignalSpy errorSpy(&controller, &FirmwareUpgradeController::error);

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller.cancel();
    QCOMPARE(controller.flashState(), FlashState::Idle);

    // What the worker thread sent before it saw the cancel
    controller._foundBoardInfo(5, kTestBoardId, 0);
    controller._error(QStringLiteral("late"));
    QCOMPARE(controller.flashState(), FlashState::Idle);

    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);
    QCOMPARE(controller.flashState(), FlashState::SelectingFirmware);
    controller.prepareFirmware(firmwarePath);
    QCOMPARE(controller.flashState(), FlashState::Downloading);
    controller.cancel();
    QCOMPARE(controller.flashState(), FlashState::Idle);
    QCOMPARE(errorSpy.size(), 0);
}

void FirmwareUpgradeControllerTest::_cancelledDeviceIsIgnored()
{
    FirmwareUpgradeController controller;
    PX4FirmwareUpgradeThreadController* const threadController = controller._threadController;
    controller.flashPort(QStringLiteral("noSuchPort"));
    const int cancelledAttempt = threadController->_attempt;
    controller.cancel();
    controller.flashPort(QStringLiteral("otherPort"));

    // What the worker thread was busy with while the user chose another device
    threadController->_foundBoardInfo(cancelledAttempt, 0, Bootloader::boardIDSiKRadio1000, 0);
    threadController->_error(cancelledAttempt, QStringLiteral("late"));
    QCOMPARE(controller.flashState(), FlashState::WaitingForBootloader);
    QVERIFY(!controller.boardConnected());

    threadController->_foundBoardInfo(threadController->_attempt, 5, kTestBoardId, 0);
    QCOMPARE(controller.flashState(), FlashState::SelectingFirmware);
    QCOMPARE(controller._bootloaderBoardID, static_cast<uint32_t>(kTestBoardId));
}

void FirmwareUpgradeControllerTest::_metaDataCachedAfterFlash()
{
    // The extracted files sit beside the settings, in a directory shared with the user's QGC.
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    const QSettings userSettings;
    const QString userSettingsPath = QFileInfo(QFileInfo(userSettings.fileName()).path()).path();
    QSettings::setPath(userSettings.format(), QSettings::UserScope, settingsDir.path());
    const auto restorePath = qScopeGuard([&] { QSettings::setPath(userSettings.format(), QSettings::UserScope, userSettingsPath); });
    const QString airframePath = ParameterManager::cachedAirframeMetaDataFile();
    const QString parameterPath = ParameterManager::cachedParameterMetaDataFile();
    QVERIFY2(airframePath.startsWith(settingsDir.path()), qPrintable(airframePath));
    QVERIFY2(parameterPath.startsWith(settingsDir.path()), qPrintable(parameterPath));
    QVERIFY(QDir().mkpath(QFileInfo(airframePath).path()));

    // The firmware plugin keeps a versioned copy in the test run's cache.
    const QDir cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
    const QString versionedPath = cache.filePath(QStringLiteral("ParameterMetaData/ParameterFactMetaData_%1.42.1.json").arg(MAV_AUTOPILOT_PX4));
    const QByteArray parameters(R"({"parameter_version_major":42,"parameter_version_minor":1})");
    const QByteArray airframes("<airframes/>");
    QJsonObject json = QJsonDocument::fromJson(px4FirmwareFile(kTestBoardId, QByteArray(64, 'x'), QString())).object();
    json["airframe_xml_size"] = airframes.size();
    json["airframe_xml"] = QString::fromLatin1(qCompress(airframes).mid(4).toBase64());
    json["parameter_xml_size"] = parameters.size();
    json["parameter_xml"] = QString::fromLatin1(qCompress(parameters).mid(4).toBase64());
    const QString path = writeTempFile(QStringLiteral("test.px4"), QJsonDocument(json).toJson());
    FirmwareUpgradeController controller;
    controller.flashPort(QStringLiteral("noSuchPort"));
    controller._foundBoardInfo(5, kTestBoardId, 0);

    controller.prepareFirmware(path);
    QVERIFY_TRUE_WAIT(controller.flashState() == FlashState::FirmwareReady, TestTimeout::mediumMs());
    QVERIFY(!QFile::exists(airframePath));
    QVERIFY(!QFile::exists(parameterPath));
    QVERIFY(!QFile::exists(versionedPath));

    const auto removeVersioned = qScopeGuard([&] { QFile::remove(versionedPath); });
    controller._flashComplete();
    QCOMPARE(TestFixtures::readFile(airframePath), airframes);
    QCOMPARE(TestFixtures::readFile(parameterPath), parameters);
    if (FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassPX4)) {
        QCOMPARE(TestFixtures::readFile(versionedPath), parameters);
    }
}

void FirmwareUpgradeControllerTest::_replugEndsIgnoring()
{
    PX4FirmwareUpgradeThreadController threadController;
    PX4FirmwareUpgradeThreadWorker worker(&threadController);
    worker._init();
    worker._targetSystemLocation = QStringLiteral("noSuchPort");
    worker._ignoredPorts = {QStringLiteral("unpluggedPort")};

    worker._findBoardOnce();

    QVERIFY(worker._ignoredPorts.isEmpty());
}

void FirmwareUpgradeControllerTest::_macPortIsListedOnce()
{
    const QStringList ports{"/dev/cu.SLAB_USBtoUART", "/dev/tty.SLAB_USBtoUART", "/dev/tty.alone", "/dev/ttyUSB0"};
    const auto isDuplicate = [&ports](const QString& port) { return PX4FirmwareUpgradeThreadWorker::_isDuplicatePort(port, ports); };

    QVERIFY(!isDuplicate(ports.at(0)));
    QVERIFY(isDuplicate(ports.at(1)));
    QVERIFY(!isDuplicate(ports.at(2)));
    QVERIFY(!isDuplicate(ports.at(3)));
}

void FirmwareUpgradeControllerTest::_missingDeviceIsNotErased()
{
    // The port was never opened, as if the device had been unplugged
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression("device not open|Write failed"));

    PX4FirmwareUpgradeThreadController threadController;
    PX4FirmwareUpgradeThreadWorker worker(&threadController);
    worker._bootloader = new Bootloader(false /* sikRadio */, &worker);
    QSignalSpy errorSpy(&worker, &PX4FirmwareUpgradeThreadWorker::error);
    QSignalSpy eraseSpy(&worker, &PX4FirmwareUpgradeThreadWorker::eraseStarted);
    QSignalSpy completeSpy(&worker, &PX4FirmwareUpgradeThreadWorker::flashComplete);

    worker._flash();

    QCOMPARE(errorSpy.size(), 1);
    QCOMPARE(eraseSpy.size(), 0);
    QCOMPARE(completeSpy.size(), 0);
    QVERIFY(!worker._bootloader);
}

void FirmwareUpgradeControllerTest::_eraseFailureIsNotCompletion()
{
    // Writing to the port, which was never opened, fails the erase command
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression("device not open|Write failed"));

    PX4FirmwareUpgradeThreadController threadController;
    PX4FirmwareUpgradeThreadWorker worker(&threadController);
    worker._bootloader = new Bootloader(false /* sikRadio */, &worker);
    QSignalSpy eraseSpy(&worker, &PX4FirmwareUpgradeThreadWorker::eraseComplete);

    QVERIFY(!worker._erase());

    QCOMPARE(eraseSpy.size(), 0);
    QVERIFY(worker._bootloader->errorString().contains(QStringLiteral("Erase failed")));
}

void FirmwareUpgradeControllerTest::_bootloaderIsReleased()
{
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression("device not open|Write failed"));

    auto* const threadController = new PX4FirmwareUpgradeThreadController;
    QPointer<PX4FirmwareUpgradeThreadWorker> threadWorker = threadController->_worker;
    QVERIFY(threadWorker);
    // Without a parent, so that only the release can delete it
    QPointer<Bootloader> bootloader;
    {
        PX4FirmwareUpgradeThreadWorker worker(threadController);
        bootloader = new Bootloader(false /* sikRadio */);
        worker._bootloader = bootloader;
    }
    QVERIFY(!bootloader);

    delete threadController;
    QVERIFY(!threadWorker);
}

UT_REGISTER_TEST(FirmwareUpgradeControllerTest)
