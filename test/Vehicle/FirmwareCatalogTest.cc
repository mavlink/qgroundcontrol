#include "FirmwareCatalogTest.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "Bootloader.h"
#include "FirmwareCatalog.h"

namespace {

using Controller = FirmwareUpgradeController;

constexpr const char* kCatalogLog = "Vehicle.VehicleSetup.FirmwareCatalog";

QString writeCatalogFile(const QTemporaryDir& dir, const QByteArray& contents)
{
    QFile file(dir.filePath(QStringLiteral("catalog.json")));
    if (file.open(QIODevice::WriteOnly)) {
        file.write(contents);
    }
    return file.fileName();
}

QJsonObject manifestFirmware(int boardId, const QString& platform, const QString& type, const QString& version, const QString& commit)
{
    return {
        {"board_id", boardId},
        {"platform", platform},
        {"mav-type", "Copter"},
        {"format", "apj"},
        {"mav-firmware-version-type", type},
        {"mav-firmware-version-str", version},
        {"git-sha", commit},
        {"url", QStringLiteral("https://example.com/%1/%2.apj").arg(type, platform)},
        {"image_size", 1000},
        {"bootloader_str", QJsonArray{platform + QStringLiteral("-BL")}},
    };
}

QByteArray manifest(const QJsonArray& firmware)
{
    return QJsonDocument(QJsonObject{{"firmware", firmware}}).toJson();
}

QStringList boardNames(const QList<FirmwareCatalog::Entry>& entries)
{
    QStringList names;
    for (const FirmwareCatalog::Entry& entry : entries) {
        names.append(entry.boardName);
    }
    return names;
}

}  // namespace

void FirmwareCatalogTest::_compareVersions_data()
{
    QTest::addColumn<QString>("older");
    QTest::addColumn<QString>("newer");

    QTest::newRow("number") << QStringLiteral("v1.9.0") << QStringLiteral("v1.18.0");
    QTest::newRow("pre-release before release") << QStringLiteral("v1.18.0-rc3") << QStringLiteral("v1.18.0");
    QTest::newRow("beta before rc") << QStringLiteral("v1.18.0-beta2") << QStringLiteral("v1.18.0-rc1");
    QTest::newRow("pre-release number") << QStringLiteral("v1.18.0-rc2") << QStringLiteral("v1.18.0-rc10");
    QTest::newRow("beta after older release") << QStringLiteral("4.7.3") << QStringLiteral("V4.7.4-beta1");
}

void FirmwareCatalogTest::_compareVersions()
{
    QFETCH(QString, older);
    QFETCH(QString, newer);

    QVERIFY(FirmwareCatalog::compareVersions(older, newer) < 0);
    QVERIFY(FirmwareCatalog::compareVersions(newer, older) > 0);
    QCOMPARE(FirmwareCatalog::compareVersions(older, older), 0);
}

void FirmwareCatalogTest::_px4LatestVersions_data()
{
    QTest::addColumn<QByteArray>("releases");
    QTest::addColumn<QString>("stable");
    QTest::addColumn<QString>("beta");
    QTest::addColumn<bool>("betaOlder");

    QTest::newRow("newer beta") << QByteArray(R"([{"tag_name": "v1.16.0-beta1", "prerelease": true}, {"tag_name": "v1.15.2", "prerelease": false}])") << QStringLiteral("v1.15.2")
                                << QStringLiteral("v1.16.0-beta1") << false;
    QTest::newRow("overtaken beta") << QByteArray(R"([{"tag_name": "v1.18.0", "prerelease": false}, {"tag_name": "v1.18.0-rc3", "prerelease": true}])") << QStringLiteral("v1.18.0")
                                    << QStringLiteral("v1.18.0-rc3") << true;
    QTest::newRow("late fix for older version") << QByteArray(R"([{"tag_name": "v1.16.3", "prerelease": false}, {"tag_name": "v1.17.0", "prerelease": false}])")
                                                << QStringLiteral("v1.17.0") << QString() << false;
}

void FirmwareCatalogTest::_px4LatestVersions()
{
    QFETCH(QByteArray, releases);
    QFETCH(QString, stable);
    QFETCH(QString, beta);
    QFETCH(bool, betaOlder);
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;

    catalog._px4ReleasesDownloadComplete(true, writeCatalogFile(tempDir, releases), QString());

    QCOMPARE(catalog.px4Version(Controller::StableFirmware), stable);
    QCOMPARE(catalog.px4Version(Controller::BetaFirmware), beta);
    QCOMPARE(catalog.px4BetaOlderThanStable(), betaOlder);
}

void FirmwareCatalogTest::_px4BadReleasesKeepVersions_data()
{
    QTest::addColumn<QByteArray>("contents");
    QTest::addColumn<QString>("warning");

    QTest::newRow("invalid json") << QByteArray("{ invalid json") << QStringLiteral("Unable to open px4 releases json document");
    QTest::newRow("not an array") << QByteArray(R"({"tag_name": "v1.15.2"})") << QStringLiteral("px4 releases json document is not an array");
}

void FirmwareCatalogTest::_px4BadReleasesKeepVersions()
{
    QFETCH(QByteArray, contents);
    QFETCH(QString, warning);
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;
    catalog._px4StableVersion = QStringLiteral("v1.0.0");

    expectLogMessage(kCatalogLog, QtWarningMsg, QRegularExpression(warning));
    catalog._px4ReleasesDownloadComplete(true, writeCatalogFile(tempDir, contents), QString());
    verifyExpectedLogMessage();

    QCOMPARE(catalog.px4Version(Controller::StableFirmware), QStringLiteral("v1.0.0"));
}

void FirmwareCatalogTest::_px4AndRadioUrls()
{
    const FirmwareCatalog catalog;
    const auto url = [&catalog](FirmwareCatalog::Stack stack, FirmwareCatalog::BuildType buildType, uint32_t boardId) {
        const QList<FirmwareCatalog::Entry> entries = catalog.entries(stack, buildType, Controller::DefaultVehicleFirmware, boardId);
        return entries.size() == 1 ? entries.first().url : QString();
    };

    QCOMPARE(url(Controller::AutoPilotStackPX4, Controller::StableFirmware, 53), QStringLiteral("https://px4-travis.s3.amazonaws.com/Firmware/stable/px4_fmu-v6x_default.px4"));
    QCOMPARE(url(Controller::AutoPilotStackPX4, Controller::DeveloperFirmware, 53), QStringLiteral("https://px4-travis.s3.amazonaws.com/Firmware/master/px4_fmu-v6x_default.px4"));
    QVERIFY(url(Controller::AutoPilotStackPX4, Controller::StableFirmware, 0).isEmpty());
    QCOMPARE(url(Controller::SiKRadio, Controller::StableFirmware, Bootloader::boardIDSiKRadio1000), QStringLiteral("https://firmware.ardupilot.org/SiK/stable/radio~hm_trp.ihx"));
    QCOMPARE(url(Controller::SiKRadio, Controller::StableFirmware, Bootloader::boardIDSiKRadio1060), QStringLiteral("https://firmware.ardupilot.org/SiK/stable/radio~hb1060.ihx"));
}

void FirmwareCatalogTest::_arduPilotFailureEndsDownload_data()
{
    QTest::addColumn<bool>("downloaded");
    QTest::addColumn<QString>("warning");

    QTest::newRow("download failed") << false << QStringLiteral("ArduPilot Manifest download failed");
    QTest::newRow("bad file") << true << QStringLiteral("Json file read failed");
}

void FirmwareCatalogTest::_arduPilotFailureEndsDownload()
{
    QFETCH(bool, downloaded);
    QFETCH(QString, warning);
    FirmwareCatalog catalog;
    catalog._setDownloadingArduPilotManifest(true);
    QSignalSpy downloadingSpy(&catalog, &FirmwareCatalog::downloadingArduPilotManifestChanged);
    QVERIFY(downloadingSpy.isValid());

    expectLogMessage(kCatalogLog, QtWarningMsg, QRegularExpression(warning));
    catalog._arduPilotManifestDownloadComplete(downloaded, QStringLiteral("noSuchFile.json"), QStringLiteral("simulated error"));
    verifyExpectedLogMessage();

    QVERIFY(!catalog.downloadingArduPilotManifest());
    QCOMPARE(downloadingSpy.size(), 1);
}

void FirmwareCatalogTest::_arduPilotEntries()
{
    QJsonObject branded = manifestFirmware(140, "CubeOrange", "OFFICIAL", "V4.7.3", "aaaaaaaa11");
    branded["brand_name"] = "Cube Orange";
    QJsonObject brandedBeta = manifestFirmware(140, "CubeOrange", "BETA", "V4.7.4-beta1", "bbbbbbbb11");
    brandedBeta["brand_name"] = "Cube Orange";
    QJsonObject nuttx = manifestFirmware(140, "px4-v4", "OFFICIAL", "V3.6.0", "cccccccc11");
    nuttx["format"] = "px4";
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;

    catalog._arduPilotManifestDownloadComplete(
        true,
        writeCatalogFile(
            tempDir,
            manifest({
                branded,
                brandedBeta,
                nuttx,
                manifestFirmware(140, "CubeOrange-heli", "OFFICIAL", "V4.7.3", "aaaaaaaa11"),
                manifestFirmware(140, "CubeOrange", "STABLE-4.6.0", "V4.6.0", "dddddddd11"),
                manifestFirmware(7, "Old", "OFFICIAL", "V4.7.3", "aaaaaaaa11"),
                manifestFirmware(7, "Old", "BETA", "V4.5.0-beta1", "eeeeeeee11"),
            })),
        QString());

    const QList<FirmwareCatalog::Entry> stable = catalog.entries(Controller::AutoPilotStackAPM, Controller::StableFirmware, Controller::CopterFirmware, 140);
    QCOMPARE(stable.size(), 1);
    QCOMPARE(stable.first().boardName, QStringLiteral("Cube Orange"));
    QCOMPARE(stable.first().platform, QStringLiteral("CubeOrange"));
    QCOMPARE(stable.first().version, QStringLiteral("4.7.3"));
    QCOMPARE(stable.first().url, QStringLiteral("https://example.com/OFFICIAL/CubeOrange.apj"));
    QCOMPARE(stable.first().size, 1000U);
    QCOMPARE(stable.first().bootloaderNames, QStringList(QStringLiteral("CubeOrange-BL")));

    const QList<FirmwareCatalog::Entry> beta = catalog.entries(Controller::AutoPilotStackAPM, Controller::BetaFirmware, Controller::CopterFirmware, 140);
    QCOMPARE(beta.size(), 1);
    QCOMPARE(beta.first().version, QStringLiteral("4.7.4-beta1"));
    QVERIFY(!beta.first().olderThanStable);

    const QList<FirmwareCatalog::Entry> oldBeta = catalog.entries(Controller::AutoPilotStackAPM, Controller::BetaFirmware, Controller::CopterFirmware, 7);
    QCOMPARE(oldBeta.size(), 1);
    QVERIFY(oldBeta.first().olderThanStable);

    QVERIFY(catalog.entries(Controller::AutoPilotStackAPM, Controller::StableFirmware, Controller::PlaneFirmware, 140).isEmpty());
}

void FirmwareCatalogTest::_arduPilotSharedBoardId()
{
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;
    catalog._arduPilotManifestDownloadComplete(
        true,
        writeCatalogFile(tempDir,
                         manifest({
                             manifestFirmware(Bootloader::boardIDPX4FMUV2, "fmuv2", "OFFICIAL", "V4.7.3", "aaaaaaaa11"),
                             manifestFirmware(Bootloader::boardIDPX4FMUV2, "fmuv3", "OFFICIAL", "V4.7.3", "aaaaaaaa11"),
                             manifestFirmware(Bootloader::boardIDPX4FMUV2, "CubeBlack", "OFFICIAL", "V4.7.3", "aaaaaaaa11"),
                         })),
        QString());

    const auto names = [&catalog](uint32_t boardId) {
        return boardNames(catalog.entries(Controller::AutoPilotStackAPM, Controller::StableFirmware, Controller::CopterFirmware, boardId));
    };
    QCOMPARE(names(Bootloader::boardIDPX4FMUV2), QStringList({"fmuv2", "fmuv3", "CubeBlack"}));
    // FMUv3 has the flash space which the fmuv2 build leaves out features for
    QCOMPARE(names(Bootloader::boardIDPX4FMUV3), QStringList({"fmuv3", "CubeBlack"}));
}

void FirmwareCatalogTest::_arduPilotVersionForCommit()
{
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;
    catalog._arduPilotManifestDownloadComplete(
        true,
        writeCatalogFile(tempDir,
                         manifest({
                             manifestFirmware(140, "CubeOrange", "OFFICIAL", "V4.7.3", "d9c5097c3d83"),
                             manifestFirmware(140, "CubeOrange-bdshot", "OFFICIAL", "4.7.3", "d9c5097c3d83"),
                             manifestFirmware(140, "CubeOrange", "DEV", "V4.8.0-dev", "5813fd62841f"),
                             manifestFirmware(140, "Other", "DEV", "V1.9.0-dev", "5813fd62841f"),
                         })),
        QString());

    QCOMPARE(catalog.arduPilotVersionForCommit(QStringLiteral("d9c5097c"), 140), QStringLiteral("4.7.3"));
    QVERIFY(catalog.arduPilotVersionForCommit(QStringLiteral("d9c5097c"), 7).isEmpty());
    QVERIFY(catalog.arduPilotVersionForCommit(QStringLiteral("5813fd62"), 140).isEmpty());
    QVERIFY(catalog.arduPilotVersionForCommit(QString(), 140).isEmpty());
}

void FirmwareCatalogTest::_px4ReleaseNotes()
{
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;
    const auto notes = [&catalog](const QString& version) { return catalog.releaseNotes(Controller::AutoPilotStackPX4, Controller::DefaultVehicleFirmware, version); };
    QVERIFY(notes(QStringLiteral("v1.18.0")).text.isEmpty());

    catalog._px4ReleasesDownloadComplete(
        true,
        writeCatalogFile(
            tempDir, QByteArray(R"([{"tag_name": "v1.18.0", "prerelease": false, "body": "## New!!\n!![shot](http://example.com/a.png) <img src=x> a < b <https://px4.io>"},
                                              {"tag_name": "v1.18.0-rc3", "prerelease": true, "body": "Candidate"},
                                              {"tag_name": "v1.17.0", "prerelease": false, "body": null}])")),
        QString());

    QVERIFY(notes(QStringLiteral("v1.18.0")).richText);
    QCOMPARE(notes(QStringLiteral("v1.18.0")).url, QStringLiteral("https://github.com/PX4/PX4-Autopilot/releases/tag/v1.18.0"));
    // Nothing is left which would be loaded to show it
    const QString text = notes(QStringLiteral("v1.18.0")).text;
    QVERIFY(text.contains(QStringLiteral("<h2")));
    QVERIFY(!text.contains(QStringLiteral("<img")));
    QVERIFY(text.contains(QStringLiteral("&lt;img src=x&gt; a &lt; b")));
    QVERIFY(text.contains(QStringLiteral("href=\"http://example.com/a.png\"")));
    // The page colors the links
    QVERIFY(!text.contains(QStringLiteral("color:")));
    QVERIFY(notes(QStringLiteral("v1.18.0-rc3")).text.contains(QStringLiteral("Candidate")));
    QVERIFY(notes(QStringLiteral("v1.17.0")).text.isEmpty());
    QVERIFY(notes(QString()).url.isEmpty());
}

void FirmwareCatalogTest::_arduPilotNotesForVersion_data()
{
    QTest::addColumn<QString>("version");
    QTest::addColumn<QString>("notes");

    QTest::newRow("first") << QStringLiteral("4.7.4-beta1") << QStringLiteral("Changes from 4.7.3\n\n1) Sensors\n- Release 4.7.0 driver is back");
    QTest::newRow("release of two") << QStringLiteral("4.7.3") << QStringLiteral("Both");
    QTest::newRow("beta of two") << QStringLiteral("4.7.3-beta1") << QStringLiteral("Both");
    QTest::newRow("no space before slash") << QStringLiteral("4.7.0") << QStringLiteral("Final");
    QTest::newRow("beta is not its release") << QStringLiteral("4.7.0-beta7") << QStringLiteral("Seventh");
    QTest::newRow("old heading") << QStringLiteral("4.5.0-beta1") << QStringLiteral("Old beta");
    QTest::newRow("last") << QStringLiteral("4.1.2") << QStringLiteral("Last");
    QTest::newRow("part of a version") << QStringLiteral("4.7") << QString();
    QTest::newRow("unknown") << QStringLiteral("4.7.1") << QString();
}

void FirmwareCatalogTest::_arduPilotNotesForVersion()
{
    QFETCH(QString, version);
    QFETCH(QString, notes);
    const QString allNotes = QStringLiteral(
        "ArduPilot Release Notes:\n"
        "------------------------\n"
        "Release 4.7.4-beta1 30-Nov-2026\n\nChanges from 4.7.3\n\n1) Sensors\n- Release 4.7.0 driver is back\n\n"
        "------------------------\n"
        "Release 4.7.3 14-November-2026 / 4.7.3-beta1 13-Oct-2026\n\nBoth\n"
        "------------------------\n"
        "Release 4.7.0 21-July-2026/ 4.7.0-beta8 13-July-2026\nFinal\n"
        "Release 4.7.0-beta7 1-July-2026\nSeventh\n"
        "Sub-4.5.0 beta1 22-February-2024\nOld beta\n"
        "Sub-4.1.2 22-February-2024\nLast\n");

    QCOMPARE(FirmwareCatalog::_arduPilotNotesForVersion(allNotes, version), notes);
}

void FirmwareCatalogTest::_arduPilotNotesPerVehicle()
{
    QTemporaryDir tempDir;
    FirmwareCatalog catalog;
    QSignalSpy notesSpy(&catalog, &FirmwareCatalog::arduPilotNotesChanged);
    QVERIFY(notesSpy.isValid());

    catalog._arduPilotNotesDownloadComplete(QStringLiteral("ArduCopter"), true, writeCatalogFile(tempDir, "Release 4.7.3 14-November-2026\r\nFor copters\r\n"), QString());

    QCOMPARE(notesSpy.size(), 1);
    const auto notes = [&catalog](Controller::FirmwareVehicleType_t vehicleType) {
        return catalog.releaseNotes(Controller::AutoPilotStackAPM, vehicleType, QStringLiteral("4.7.3"));
    };
    QCOMPARE(notes(Controller::CopterFirmware).text, QStringLiteral("For copters"));
    QVERIFY(!notes(Controller::CopterFirmware).richText);
    QCOMPARE(notes(Controller::HeliFirmware).text, QStringLiteral("For copters"));
    QVERIFY(notes(Controller::PlaneFirmware).text.isEmpty());
    QCOMPARE(notes(Controller::PlaneFirmware).url, QStringLiteral("https://github.com/ArduPilot/ardupilot/blob/master/ArduPlane/ReleaseNotes.txt"));
}

void FirmwareCatalogTest::_arduPilotNotesFailure_data()
{
    QTest::addColumn<bool>("downloaded");
    QTest::addColumn<QString>("warning");

    QTest::newRow("download failed") << false << QStringLiteral("ArduPilot release notes download failed");
    QTest::newRow("no file") << true << QStringLiteral("Unable to open ArduPilot release notes");
}

void FirmwareCatalogTest::_arduPilotNotesFailure()
{
    QFETCH(bool, downloaded);
    QFETCH(QString, warning);
    FirmwareCatalog catalog;
    catalog._downloadingArduPilotNotes.insert(QStringLiteral("Rover"));
    QVERIFY(catalog.downloadingArduPilotNotes(Controller::RoverFirmware));

    expectLogMessage(kCatalogLog, QtWarningMsg, QRegularExpression(warning));
    catalog._arduPilotNotesDownloadComplete(QStringLiteral("Rover"), downloaded, QStringLiteral("noSuchFile.txt"), QStringLiteral("simulated error"));
    verifyExpectedLogMessage();

    QVERIFY(!catalog.downloadingArduPilotNotes(Controller::RoverFirmware));
    // Not kept, so that it is tried again
    QVERIFY(catalog._arduPilotNotes.isEmpty());
}

UT_REGISTER_TEST(FirmwareCatalogTest, TestLabel::Unit, TestLabel::Vehicle)
