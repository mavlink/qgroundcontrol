#include "VehicleCameraControlTest.h"

#include <cstring>
#include <memory>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "FTPManager.h"
#include "FileFixtures.h"
#include "Fixtures/VehicleTime.h"
#include "LinkManager.h"
#include "MavlinkCameraControlInterface.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MockLinkCamera.h"
#include "MultiVehicleManager.h"
#include "QGCCameraManager.h"
#include "QGCVideoStreamInfo.h"
#include "SettingsManager.h"
#include "SimulatedCameraControl.h"
#include "Vehicle.h"
#include "VehicleCameraControl.h"
#include "VideoManager.h"
#include "VideoManager/VideoTestHelpers.h"
#include "VideoSettings.h"
#include "VideoStreamController.h"

namespace {

class CameraControlProbe : public VehicleCameraControl
{
public:
    using VehicleCameraControl::VehicleCameraControl;

    QString cacheFile() const { return _cacheFile; }

    QByteArray offlineDefinition;

protected:
    QByteArray _readOfflineDefinition() override { return offlineDefinition; }
};

/// A definition whose only parameter is not a setting: setup does not wait for the camera to send its value
QByteArray cameraDefinition(const QByteArray& model)
{
    return "<mavlinkcamera><definition version=\"1\"><model>" + model +
        "</model><vendor>Acme</vendor></definition><parameters><parameter name=\"CAM_X\" type=\"uint32\" default=\"0\" control=\"0\">"
        "<description>X</description></parameter></parameters></mavlinkcamera>";
}

/// A camera with its definition at a path on the MockLink vehicle. If there is no such file, the download fails, unless
/// the test completes it first
mavlink_camera_information_t cameraWithDefinitionAt(const char* path)
{
    mavlink_camera_information_t info{};
    memcpy(info.vendor_name, "Acme", 5);
    memcpy(info.model_name, "Cam", 4);
    const QByteArray uri = QStringLiteral("mftp://[;comp=%1]%2").arg(MAV_COMP_ID_AUTOPILOT1).arg(QLatin1StringView(path)).toUtf8();
    memcpy(info.cam_definition_uri, uri.constData(), static_cast<size_t>(uri.size()));
    return info;
}

MockConfiguration* newMockConfiguration(const QString& name)
{
    auto* mockConfig = new MockConfiguration(name);
    mockConfig->setFirmwareType(MAV_AUTOPILOT_PX4);
    mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
    return mockConfig;
}

/// Points the app save path at rootPath until the returned guard goes out of scope.
[[nodiscard]] auto overrideSavePath(const QString& rootPath)
{
    Fact* savePathFact = SettingsManager::instance()->appSettings()->savePath();
    const QVariant originalSavePath = savePathFact->rawValue();
    savePathFact->setRawValue(rootPath);
    return qScopeGuard([savePathFact, originalSavePath]() { savePathFact->setRawValue(originalSavePath); });
}

}  // namespace

void VehicleCameraControlTest::_testRecordTimeShowsHoursOnlyWhenNeeded_data()
{
    QTest::addColumn<quint32>("milliseconds");
    QTest::addColumn<QString>("expected");

    QTest::newRow("start") << 0u << QStringLiteral("00:00");
    QTest::newRow("part of a second") << 999u << QStringLiteral("00:00");
    QTest::newRow("seconds") << 5000u << QStringLiteral("00:05");
    QTest::newRow("last before an hour") << 3599999u << QStringLiteral("59:59");
    QTest::newRow("an hour") << 3600000u << QStringLiteral("1:00:00");
    QTest::newRow("hours") << 3723000u << QStringLiteral("1:02:03");
    QTest::newRow("past a day") << 90000000u << QStringLiteral("25:00:00");
}

void VehicleCameraControlTest::_testRecordTimeShowsHoursOnlyWhenNeeded()
{
    QFETCH(quint32, milliseconds);
    QFETCH(QString, expected);

    QCOMPARE(MavlinkCameraControlInterface::recordTimeToString(milliseconds), expected);
}

void VehicleCameraControlTest::_testNameFieldReadIsBounded()
{
    // CAMERA_INFORMATION.vendor_name and model_name are uint8_t[32] filled straight from
    // the wire. MAVLink does not guarantee a NUL, so reading them as C strings runs past
    // the array into whatever follows it in the struct.
    struct
    {
        uint8_t vendor[32];
        uint8_t model[32];
    } wire{};

    memset(wire.vendor, 'A', sizeof(wire.vendor));
    memcpy(wire.model, "SHOULD_NOT_APPEAR", 18);

    const QString bounded = QGCMAVLink::boundedStringField(wire.vendor);

    QCOMPARE(bounded.length(), 32);
    QVERIFY(!bounded.contains(QLatin1String("SHOULD_NOT_APPEAR")));

    // A short, properly terminated field must still read normally.
    memset(&wire, 0, sizeof(wire));
    memcpy(wire.vendor, "Sony", 5);
    QCOMPARE(QGCMAVLink::boundedStringField(wire.vendor), QStringLiteral("Sony"));

    // QGC has always decoded these names as UTF-8, so a non-ASCII name must not turn into Latin-1 mojibake.
    static constexpr char utf8Name[] = "C\xC3\xA1mara";
    memset(&wire, 0, sizeof(wire));
    memcpy(wire.vendor, utf8Name, sizeof(utf8Name));
    QCOMPARE(QGCMAVLink::boundedStringField(wire.vendor), QStringLiteral("C\u00e1mara"));
}

void VehicleCameraControlTest::_testCameraNamesCannotSteerCachePath()
{
    // The vendor/model strings are formatted into the camera-definition cache file name.
    // Whatever they contain, the result has to stay a single component inside the cache
    // directory.
    const QString base = QDir::cleanPath(QDir(tempDirPath()).absolutePath());

    const QList<QPair<QString, QString>> hostile = {
        {QStringLiteral("../../../Desktop/QGC01_PWNED"), QStringLiteral("marker")},
        {QStringLiteral("..\\..\\..\\Desktop\\PWNED"), QStringLiteral("marker")},
        {QStringLiteral("C:\\Windows\\Temp\\PWNED"), QStringLiteral("marker")},
        {QStringLiteral("/etc/cron.d/PWNED"), QStringLiteral("marker")},
        {QStringLiteral("T.txt:"), QStringLiteral("s")},
        {QStringLiteral("vendor"), QStringLiteral("../../evil")},
        {QStringLiteral(".."), QStringLiteral("..")},
        {QString(), QStringLiteral("marker")},
    };

    for (const auto& testCase : hostile) {
        const QString token = VehicleCameraControl::cacheFileToken(testCase.first, testCase.second, 1);
        const QString candidateFilePath = QDir(base).filePath(token + QStringLiteral(".xml"));

        QVERIFY2(VehicleCameraControl::pathIsInside(base, candidateFilePath), qPrintable(candidateFilePath));

        // It must be one component: no separator, and no drive or NTFS stream qualifier.
        QVERIFY2(!token.contains(QLatin1Char('/')), qPrintable(token));
        QVERIFY2(!token.contains(QLatin1Char('\\')), qPrintable(token));
        QVERIFY2(!token.contains(QLatin1Char(':')), qPrintable(token));
    }

    // An unset cache directory must be refused rather than becoming a write at "/".
    QVERIFY(!VehicleCameraControl::pathIsInside(QString(), QStringLiteral("/v_m_001.xml")));
}

void VehicleCameraControlTest::_testOrdinaryCameraNamesUnchanged()
{
    // Containment must not mangle a real camera's cache file name beyond replacing
    // characters that cannot appear in one.
    QCOMPARE(VehicleCameraControl::pathSafeNameToken(QStringLiteral("Sony")), QStringLiteral("Sony"));
    QCOMPARE(VehicleCameraControl::pathSafeNameToken(QStringLiteral("ILCE-7RM4")), QStringLiteral("ILCE-7RM4"));
    QCOMPARE(VehicleCameraControl::pathSafeNameToken(QStringLiteral("Skynode.v2")), QStringLiteral("Skynode.v2"));
    QCOMPARE(VehicleCameraControl::pathSafeNameToken(QStringLiteral("FLIR Boson")), QStringLiteral("FLIR_Boson"));
    QCOMPARE(VehicleCameraControl::pathSafeNameToken(QString()), QStringLiteral("unknown"));

    const QString token = VehicleCameraControl::cacheFileToken(QStringLiteral("Sony"), QStringLiteral("ILCE-7RM4"), 7);
    QVERIFY2(token.startsWith(QStringLiteral("Sony_ILCE-7RM4_")), qPrintable(token));
    QVERIFY2(token.endsWith(QStringLiteral("_007")), qPrintable(token));
    QCOMPARE(token, VehicleCameraControl::cacheFileToken(QStringLiteral("Sony"), QStringLiteral("ILCE-7RM4"), 7));
}

void VehicleCameraControlTest::_testDistinctCameraNamesDoNotShareCacheFile()
{
    // pathSafeNameToken() is lossy; distinct cameras must still get distinct cache files.
    const QList<QPair<QPair<QString, QString>, QPair<QString, QString>>> collidingAfterSanitising = {
        {{QStringLiteral("FLIR"), QStringLiteral("Boson 640")}, {QStringLiteral("FLIR"), QStringLiteral("Boson_640")}},
        {{QStringLiteral("FLIR"), QStringLiteral("Boson/640")}, {QStringLiteral("FLIR"), QStringLiteral("Boson:640")}},
        {{QStringLiteral("\u5927\u7586"), QStringLiteral("Cam")}, {QStringLiteral("\u6d77\u5eb7"), QStringLiteral("Cam")}},
        {{QStringLiteral(".Cam"), QStringLiteral("X")}, {QStringLiteral("Cam"), QStringLiteral("X")}},
        {{QStringLiteral("A_B"), QStringLiteral("C")}, {QStringLiteral("A"), QStringLiteral("B_C")}},
        {{QStringLiteral("Sony"), QStringLiteral("X")}, {QStringLiteral("sony"), QStringLiteral("X")}},
    };

    for (const auto& pair : collidingAfterSanitising) {
        const QString first = VehicleCameraControl::cacheFileToken(pair.first.first, pair.first.second, 1);
        const QString second = VehicleCameraControl::cacheFileToken(pair.second.first, pair.second.second, 1);
        QVERIFY2(first.compare(second, Qt::CaseInsensitive) != 0, qPrintable(first + QStringLiteral(" == ") + second));
    }
}

void VehicleCameraControlTest::_connectVehicle(MockConfiguration* mockConfig)
{
    QVERIFY_NO_FAILURE(_connectMockLink([mockConfig] { return MockLink::startMockLink(mockConfig); }));
}

MavlinkCameraControlInterface* VehicleCameraControlTest::_firstCamera()
{
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    // MockLinkCamera creates two cameras.
    if (!cameraManager || !waitForCondition([cameraManager] { return cameraManager->cameras()->count() >= 2; }, TestTimeout::longMs(), u"two cameras discovered")) {
        return nullptr;
    }
    for (int i = 0; i < cameraManager->cameras()->count(); i++) {
        auto* const camera = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
        if (camera && (camera->compID() == MAV_COMP_ID_CAMERA)) {
            return camera;
        }
    }
    return nullptr;
}

void VehicleCameraControlTest::_testConstructorBuildsCacheFileFromBoundedNames()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraCacheFileTest"))));

    const QString cacheDir = SettingsManager::instance()->appSettings()->parameterSavePath();
    QVERIFY(!cacheDir.isEmpty());

    // model_name is completely full and lens_id, which follows it, is non-zero, so an
    // unbounded read would pick up the extra byte.
    mavlink_camera_information_t info{};
    memcpy(info.vendor_name, "../../evil", 11);
    memset(info.model_name, 'M', sizeof(info.model_name));
    info.lens_id = 'X';
    info.cam_definition_version = 3;

    auto camera = std::make_unique<CameraControlProbe>(&info, _vehicle, MAV_COMP_ID_CAMERA6);

    const QString expectedModel(static_cast<qsizetype>(sizeof(info.model_name)), QLatin1Char('M'));
    QCOMPARE(camera->vendor(), QStringLiteral("../../evil"));
    QCOMPARE(camera->modelName(), expectedModel);

    const QString expectedToken = VehicleCameraControl::cacheFileToken(QStringLiteral("../../evil"), expectedModel, 3);
    QCOMPARE(camera->cacheFile(), QDir::cleanPath(QDir(cacheDir).filePath(expectedToken + QStringLiteral(".xml"))));
    QVERIFY(VehicleCameraControl::pathIsInside(cacheDir, camera->cacheFile()));

    // No definition URI, so the camera initialises as a basic camera straight away.
    QVERIFY(camera->paramComplete());
}

void VehicleCameraControlTest::_testFtpDefinitionDownloadRefusedFallsBack()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraFtpFallbackTest"))));

    // parameterSavePath() is empty when the save root does not exist. Point the save path
    // at a temporary root and remove it, rather than clearing the setting, which would
    // make AppSettings create its subdirectories in the working directory.
    QTemporaryDir missingRoot;
    QVERIFY(missingRoot.isValid());
    const auto restoreSavePath = overrideSavePath(missingRoot.path());
    QVERIFY(missingRoot.remove());
    QVERIFY(SettingsManager::instance()->appSettings()->parameterSavePath().isEmpty());

    // FTPManager does one operation at a time
    QVERIFY(_vehicle->ftpManager()->listDirectory(MAV_COMP_ID_AUTOPILOT1, QStringLiteral("/")));

    // cam_definition_uri is completely full and the bytes after it are non-zero, so an
    // unbounded read would run past the array into them.
    struct
    {
        mavlink_camera_information_t info;
        char tail[4];
    } wire{};

    memcpy(wire.info.vendor_name, "Acme", 5);
    memcpy(wire.info.model_name, "Cam", 4);
    memset(wire.info.cam_definition_uri, 'A', sizeof(wire.info.cam_definition_uri));
    memcpy(wire.info.cam_definition_uri, "mftp://", 7);
    wire.info.gimbal_device_id = 'B';
    wire.info.camera_device_id = 'C';
    memcpy(wire.tail, "ZZZ", 4);

    const qsizetype uriPayloadLength = static_cast<qsizetype>(sizeof(wire.info.cam_definition_uri)) - 7;
    expectLogMessage("Camera.VehicleCameraControl", QtWarningMsg, QRegularExpression(QStringLiteral("Camera definition cache directory is not set")));
    expectLogMessage(
        "Camera.VehicleCameraControl", QtWarningMsg, QRegularExpression(QStringLiteral("Could not start camera definition ftp download: \"mftp://A{%1}\"$").arg(uriPayloadLength)));

    auto camera = std::make_unique<CameraControlProbe>(&wire.info, _vehicle, MAV_COMP_ID_CAMERA6);

    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(camera->cacheFile().isEmpty());

    // The refused download must not leave the camera waiting forever for a definition.
    QVERIFY(camera->paramComplete());
}

void VehicleCameraControlTest::_testFtpDefinitionDownloadIsSavedAsCacheFile_data()
{
    QTest::addColumn<QByteArray>("damagedCache");  // Empty: no cache file yet

    QTest::newRow("no cache file") << QByteArray();
    QTest::newRow("replaces a damaged cache file") << cameraDefinition("Cut off").chopped(20);
}

void VehicleCameraControlTest::_testFtpDefinitionDownloadIsSavedAsCacheFile()
{
    // The next connect takes whatever has the name of the cache file for the whole definition, so the file must not
    // be touched before the download is complete.
    QFETCH(QByteArray, damagedCache);

    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraFtpCacheNameTest"))));

    const auto restoreSavePath = overrideSavePath(tempDirPath());
    const QString cacheDir = SettingsManager::instance()->appSettings()->parameterSavePath();
    QVERIFY(QDir(cacheDir).exists());

    const mavlink_camera_information_t info = cameraWithDefinitionAt(MockLinkCamera::kDefinitionPath);
    const QString expectedCacheFile =
        QDir::cleanPath(QDir(cacheDir).filePath(VehicleCameraControl::cacheFileToken(QStringLiteral("Acme"), QStringLiteral("Cam"), 0) + QStringLiteral(".xml")));
    if (!damagedCache.isEmpty()) {
        QVERIFY(TestFixtures::writeFile(expectedCacheFile, damagedCache));
        expectLogMessage("Camera.VehicleCameraControl", QtWarningMsg, QRegularExpression(QStringLiteral("Could not parse cached camera definition")));
    }

    const QStringList filesBefore = QDir(cacheDir).entryList(QDir::Files);
    int progressCount = 0;
    bool cacheTouchedByDownload = false;
    QObject progressContext;
    (void) connect(_vehicle->ftpManager(), &FTPManager::commandProgress, &progressContext, [&]() {
        progressCount++;
        cacheTouchedByDownload |= (QDir(cacheDir).entryList(QDir::Files) != filesBefore) || (TestFixtures::readFile(expectedCacheFile) != damagedCache);
    });

    auto camera = std::make_unique<CameraControlProbe>(&info, _vehicle, MAV_COMP_ID_CAMERA6);
    QTRY_COMPARE_WITH_TIMEOUT(camera->modelName(), QStringLiteral("MockCam 1"), TestTimeout::longMs());

    if (!damagedCache.isEmpty()) {
        verifyExpectedLogMessage();
    }
    QVERIFY(progressCount > 0);
    QVERIFY(!cacheTouchedByDownload);
    QCOMPARE(camera->cacheFile(), expectedCacheFile);
    QCOMPARE(TestFixtures::readFile(expectedCacheFile), TestFixtures::readFile(QStringLiteral(":MockLink/Camera.Definition.xml")));

    // Nor does the download stay beside it
    QCOMPARE(QDir(cacheDir).entryList(QDir::Files), QStringList{QFileInfo(expectedCacheFile).fileName()});
}

void VehicleCameraControlTest::_testGzipFtpDefinitionIsCached()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraFtpGzipTest"))));
    const auto restoreSavePath = overrideSavePath(tempDirPath());

    const mavlink_camera_information_t info = cameraWithDefinitionAt("/missing.xml.gz");
    auto camera = std::make_unique<CameraControlProbe>(&info, _vehicle, MAV_COMP_ID_CAMERA6);

    // MockLink serves no compressed definition, so the download that has just started is reported as complete with one
    const QByteArray definition = cameraDefinition("Downloaded");
    const QString cacheFile = camera->cacheFile();
    const QString downloadedFile = writeTempFile(QStringLiteral("downloaded.xml"), TestFixtures::gzipMember(definition));
    emit _vehicle->ftpManager()->downloadComplete(downloadedFile, QString());

    QTRY_VERIFY_WITH_TIMEOUT(camera->paramComplete(), TestTimeout::longMs());
    QCOMPARE(camera->modelName(), QStringLiteral("Downloaded"));
    QCOMPARE(TestFixtures::readFile(cacheFile), definition);
    QVERIFY(!QFile::exists(downloadedFile));
    QCOMPARE(QFileInfo(cacheFile).dir().entryList(QDir::Files), QStringList{QFileInfo(cacheFile).fileName()});
}

void VehicleCameraControlTest::_testOfflineDefinitionIsNotCached()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraOfflineDefinitionTest"))));
    const auto restoreSavePath = overrideSavePath(tempDirPath());

    const mavlink_camera_information_t info = cameraWithDefinitionAt("/missing.xml");
    expectLogMessage("Camera.VehicleCameraControl", QtWarningMsg, QRegularExpression(QStringLiteral("ftp download failed")));
    auto camera = std::make_unique<CameraControlProbe>(&info, _vehicle, MAV_COMP_ID_CAMERA6);
    camera->offlineDefinition = cameraDefinition("Offline");

    QTRY_VERIFY_WITH_TIMEOUT(camera->paramComplete(), TestTimeout::longMs());
    verifyExpectedLogMessage();
    QCOMPARE(camera->modelName(), QStringLiteral("Offline"));
    // The next connection would take it for the camera's own
    QVERIFY(!QFile::exists(camera->cacheFile()));
}

void VehicleCameraControlTest::_testUnusableFtpDefinitionDoesNotStallSetup_data()
{
    QTest::addColumn<QByteArray>("downloaded");  // Empty: the download fails
    QTest::addColumn<QString>("warning");

    QTest::newRow("not on the vehicle") << QByteArray() << "Camera definition ftp download failed";
    QTest::newRow("damaged") << QByteArray::fromHex("fd377a585a00") + "damaged" << "Could not read downloaded camera definition file";
    QTest::newRow("not a camera definition") << QByteArray("<other/>") << "Unable to load camera constants";
}

void VehicleCameraControlTest::_testUnusableFtpDefinitionDoesNotStallSetup()
{
    QFETCH(QByteArray, downloaded);
    QFETCH(QString, warning);

    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraFtpUnusableTest"))));
    const auto restoreSavePath = overrideSavePath(tempDirPath());

    const mavlink_camera_information_t info = cameraWithDefinitionAt("/missing.xml.xz");

    expectLogMessage("Camera.VehicleCameraControl", QtWarningMsg, QRegularExpression(warning));
    auto camera = std::make_unique<CameraControlProbe>(&info, _vehicle, MAV_COMP_ID_CAMERA6);
    QVERIFY(!camera->paramComplete());
    if (!downloaded.isEmpty()) {
        // MockLink serves no such file, so the download that has just started is reported as complete with one
        const QString downloadedFile = writeTempFile(QStringLiteral("downloaded.xml"), downloaded);
        emit _vehicle->ftpManager()->downloadComplete(downloadedFile, QString());
        QVERIFY(!QFile::exists(downloadedFile));
    }

    QTRY_VERIFY_WITH_TIMEOUT(camera->paramComplete(), TestTimeout::longMs());
    verifyExpectedLogMessage();
    // The next connection would use it instead of asking the camera again
    QVERIFY(!QFile::exists(camera->cacheFile()));
}

void VehicleCameraControlTest::_testCameraCapFlags()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraCapFlagsTest"))));

    constexpr uint32_t kVideo = CAMERA_CAP_FLAGS_CAPTURE_VIDEO;
    constexpr uint32_t kImage = CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    constexpr uint32_t kModes = CAMERA_CAP_FLAGS_HAS_MODES;
    constexpr uint32_t kStream = CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM;
    constexpr uint32_t kImageInVideo = CAMERA_CAP_FLAGS_CAN_CAPTURE_IMAGE_IN_VIDEO_MODE;
    constexpr uint32_t kVideoInImage = CAMERA_CAP_FLAGS_CAN_CAPTURE_VIDEO_IN_IMAGE_MODE;
    constexpr uint32_t kZoom = CAMERA_CAP_FLAGS_HAS_BASIC_ZOOM;
    constexpr uint32_t kFocus = CAMERA_CAP_FLAGS_HAS_BASIC_FOCUS;
    constexpr uint32_t kTrackPoint = CAMERA_CAP_FLAGS_HAS_TRACKING_POINT;
    constexpr uint32_t kTrackRect = CAMERA_CAP_FLAGS_HAS_TRACKING_RECTANGLE;

    for (const uint32_t flags : {0u, kImage, kVideo, kStream, kImage | kModes | kZoom, kImage | kTrackPoint, kImage | kTrackRect, kImage | kTrackPoint | kTrackRect,
                                 kVideo | kImage | kModes | kImageInVideo, kVideo | kImage | kModes | kVideoInImage, kStream | kImage, kImage | kFocus,
                                 kVideo | kImage | kModes | kStream | kImageInVideo | kVideoInImage | kZoom | kTrackPoint | kTrackRect}) {
        mavlink_camera_information_t info{};
        info.flags = flags;
        const CameraControlProbe camera(&info, _vehicle, MAV_COMP_ID_CAMERA6);
        const QByteArray context = QByteArray("flags 0x") + QByteArray::number(flags, 16);

        // QGC can record a stream and grab photos from it, even if the camera itself can't do either
        QVERIFY2(camera.canRecordVideo() == bool(flags & (kVideo | kStream)), context.constData());
        QVERIFY2(camera.canTakePhoto() == bool(flags & (kImage | kStream)), context.constData());
        QVERIFY2(camera.hasImageCapture() == bool(flags & kImage), context.constData());
        QVERIFY2(camera.hasVideoCapture() == bool(flags & kVideo), context.constData());
        QVERIFY2(camera.hasModes() == bool(flags & kModes), context.constData());
        QVERIFY2(camera.hasZoom() == bool(flags & kZoom), context.constData());
        QVERIFY2(camera.hasFocus() == bool(flags & kFocus), context.constData());
        QVERIFY2(camera.hasVideoStream() == bool(flags & kStream), context.constData());
        QVERIFY2(camera.photosInVideoMode() == bool(flags & kImageInVideo), context.constData());
        QVERIFY2(camera.videoInPhotoMode() == bool(flags & kVideoInImage), context.constData());
        QVERIFY2(camera.hasTracking() == bool(flags & (kTrackPoint | kTrackRect)), context.constData());
    }
}

void VehicleCameraControlTest::_testTimeLapseIgnoredWithoutImageCapture()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraTimeLapseTest"))));

    mavlink_camera_information_t info{};
    info.flags = CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM;
    CameraControlProbe camera(&info, _vehicle, MAV_COMP_ID_CAMERA6);

    // The choice is shared by all cameras, so it can come from one that does capture images
    camera.setPhotoCaptureMode(MavlinkCameraControlInterface::PHOTO_CAPTURE_TIMELAPSE);

    // The photo comes from the video, of which there is none here
    expectLogMessage("Video.VideoManager", QtWarningMsg, QRegularExpression(QStringLiteral("No video on display to take a screenshot from")));
    expectAppMessage(QRegularExpression(QStringLiteral("no video is on display")));
    QVERIFY(camera.takePhoto());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(camera.capturePhotosState(), MavlinkCameraControlInterface::CapturePhotosStateCapturingSinglePhoto);
}

void VehicleCameraControlTest::_testPhotoCaptureModeSharedByCameras()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("CameraSharedModeTest"))));

    mavlink_camera_information_t info{};
    info.flags = CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    CameraControlProbe changedCamera(&info, _vehicle, MAV_COMP_ID_CAMERA5);
    const CameraControlProbe otherCamera(&info, _vehicle, MAV_COMP_ID_CAMERA6);
    QCOMPARE(otherCamera.photoCaptureMode(), MavlinkCameraControlInterface::PHOTO_CAPTURE_SINGLE);

    const QSignalSpy modeSpy(&otherCamera, &MavlinkCameraControlInterface::photoCaptureModeChanged);
    changedCamera.setPhotoCaptureMode(MavlinkCameraControlInterface::PHOTO_CAPTURE_TIMELAPSE);

    QCOMPARE(otherCamera.photoCaptureMode(), MavlinkCameraControlInterface::PHOTO_CAPTURE_TIMELAPSE);
    QCOMPARE(modeSpy.count(), 1);
}

void VehicleCameraControlTest::_testVideoRecording_data()
{
    QTest::addColumn<bool>("hasModes");
    QTest::newRow("video-only") << false;
    QTest::newRow("photo-and-video") << true;
}

void VehicleCameraControlTest::_testVideoRecording()
{
    QFETCH(bool, hasModes);
    auto* const config = newMockConfiguration(QStringLiteral("CameraRecording"));
    config->setEnableCamera(true);
    config->setCameraCaptureVideo(true);
    config->setCameraCaptureImage(hasModes);
    config->setCameraHasModes(hasModes);
    config->setCameraHasVideoStream(false);
    QVERIFY_NO_FAILURE(_connectVehicle(config));

    using Camera = MavlinkCameraControlInterface;
    Camera* const camera = _firstCamera();
    QVERIFY(camera);
    QCOMPARE(camera->hasModes(), hasModes);
    if (hasModes) {
        QTRY_COMPARE_WITH_TIMEOUT(camera->cameraMode(), Camera::CAM_MODE_PHOTO, TestTimeout::mediumMs());
        QCOMPARE(camera->captureVideoState(), Camera::CaptureVideoStateDisabled);
        camera->setCameraModeVideo();
        QTRY_COMPARE_WITH_TIMEOUT(camera->cameraMode(), Camera::CAM_MODE_VIDEO, TestTimeout::mediumMs());
    }

    QCOMPARE(camera->captureVideoState(), Camera::CaptureVideoStateIdle);
    QSignalSpy status(camera, &Camera::videoCaptureStatusChanged);
    QVERIFY(camera->startVideoRecording());
    QTRY_COMPARE_WITH_TIMEOUT(camera->captureVideoState(), Camera::CaptureVideoStateCapturing, TestTimeout::mediumMs());
    expectLogMessage("Camera.VehicleCameraControl", QtWarningMsg, QRegularExpression(QStringLiteral("already recording")));
    QVERIFY(!camera->startVideoRecording());
    verifyExpectedLogMessage();
    QVERIFY(camera->stopVideoRecording());
    QTRY_COMPARE_WITH_TIMEOUT(camera->captureVideoState(), Camera::CaptureVideoStateIdle, TestTimeout::mediumMs());
    QCOMPARE(status.size(), 2);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_START_CAPTURE, camera->compID()), 1);
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_STOP_CAPTURE, camera->compID()), 1);
}

void VehicleCameraControlTest::_testLocalVideoRecording()
{
    QVERIFY_NO_FAILURE(_connectVehicle(newMockConfiguration(QStringLiteral("LocalCameraRecording"))));
    VideoSettings* const settings = SettingsManager::instance()->videoSettings();
    VideoTestHelpers::FactRestorer facts;
    facts.set(SettingsManager::instance()->appSettings()->savePath(), tempDirPath());
    facts.set(settings->enableStorageLimit(), false);
    facts.set(settings->disableWhenDisarmed(), false);
    facts.set(settings->videoSource(), QString(VideoSettings::videoSourceRTSP));
    facts.set(settings->rtspUrl(), QStringLiteral("rtsp://camera.local/live"));

    VideoStreamController* const stream = VideoManager::instance()->primaryStream();
    QVERIFY(!stream->receiver());
    auto* const receiver = new FakeVideoReceiver;
    stream->setReceiver(receiver);
    const auto restoreReceiver = qScopeGuard([stream] { stream->setReceiver(nullptr); });
    QTRY_VERIFY_WITH_TIMEOUT(receiver->active(), TestTimeout::mediumMs());

    using Camera = MavlinkCameraControlInterface;
    mavlink_camera_information_t info{};
    info.flags = CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM;
    CameraControlProbe camera(&info, _vehicle, MAV_COMP_ID_CAMERA6);
    const QSignalSpy state(&camera, &Camera::captureVideoStateChanged);
    QVERIFY(camera.startVideoRecording());
    QCOMPARE(receiver->recordings.size(), 1);
    receiver->setRecording(true);
    QCOMPARE(camera.captureVideoState(), Camera::CaptureVideoStateCapturing);
    QCOMPARE(state.size(), 1);

    // A simulated camera created mid-recording must be able to stop it immediately.
    SimulatedCameraControl simulated(_vehicle);
    QCOMPARE(simulated.captureVideoState(), Camera::CaptureVideoStateCapturing);
    const QSignalSpy status(&simulated, &Camera::videoCaptureStatusChanged);
    QVERIFY(simulated.toggleVideoRecording());
    QCOMPARE(receiver->recordingStops, 1);
    receiver->setRecording(false);
    QCOMPARE(status.size(), 1);
    QCOMPARE(simulated.captureVideoState(), Camera::CaptureVideoStateIdle);
    QCOMPARE(camera.captureVideoState(), Camera::CaptureVideoStateIdle);

    const QSignalSpy capabilities(&simulated, &Camera::infoChanged);
    receiver->setDecoding(true);
    QVERIFY(simulated.hasVideoStream());
    QCOMPARE(capabilities.size(), 1);
    facts.set(settings->videoSource(), QString(VideoSettings::videoDisabled));
    QCOMPARE(simulated.captureVideoState(), Camera::CaptureVideoStateDisabled);
    QCOMPARE(capabilities.size(), 2);
}

void VehicleCameraControlTest::_testZoomTriggersCameraSettingsRequest()
{
    // A spec-minimal camera does not broadcast CAMERA_SETTINGS after a zoom change,
    // so QGC must re-request it itself once a zoom command is accepted. Otherwise
    // the zoom level (and FOV) shown by QGC goes stale after the first zoom.

    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraZoomSettingsTest"));
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraCaptureImage(true);
    mockConfig->setCameraHasBasicZoom(true);

    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));

    auto* const camera = qobject_cast<VehicleCameraControl*>(_firstCamera());
    QVERIFY2(camera, "Camera 1 (MAV_COMP_ID_CAMERA) not found in camera list");
    QVERIFY(camera->hasZoom());

    // Wait for the initial CAMERA_SETTINGS exchange to settle: the mock reports zoom
    // level 1.0, so once QGC shows it the initial request/retry cycle is complete.
    QVERIFY_TRUE_WAIT(qFuzzyCompare(camera->zoomLevel(), 1.0), TestTimeout::longMs());

    // QGC alternates between REQUEST_MESSAGE and the deprecated REQUEST_CAMERA_SETTINGS
    // on retries (dual-transport migration), so accept either as a settings request.
    auto settingsRequestCount = [this]() {
        return _mockLink->receivedRequestMessageCount(MAV_COMP_ID_CAMERA, MAVLINK_MSG_ID_CAMERA_SETTINGS) +
            _mockLink->receivedMavCommandCount(MAV_CMD_REQUEST_CAMERA_SETTINGS, MAV_COMP_ID_CAMERA);
    };

    auto& clock = TestFixtures::useManualClock(*camera);
    _mockLink->mockLinkCamera()->setZoomClock(clock);
    const int baseline = settingsRequestCount();
    camera->setZoomLevel(50.0);
    QVERIFY_TRUE_WAIT(clock.pendingCount() == 1, TestTimeout::mediumMs());
    QCOMPARE(settingsRequestCount(), baseline);
    QVERIFY(clock.advanceBy(VehicleCameraControl::kSettingsRefresh));
    QVERIFY_TRUE_WAIT(qFuzzyCompare(camera->zoomLevel(), 50.0), TestTimeout::longMs());
    QCOMPARE(settingsRequestCount(), baseline + 1);

    camera->startZoom(1);
    // Both the refresh after the ACK and the repeating zoom task are now pending.
    QVERIFY_TRUE_WAIT(clock.pendingCount() == 2, TestTimeout::mediumMs());
    for (int step = 1; step <= 2; ++step) {
        const qreal previous = camera->zoomLevel();
        QVERIFY(clock.advanceBy(VehicleCameraControl::kContinuousZoomRefresh));
        QVERIFY_TRUE_WAIT(camera->zoomLevel() > previous, TestTimeout::mediumMs());
        QCOMPARE(settingsRequestCount(), baseline + 1 + step);
    }

    camera->stopZoom();
    QVERIFY_TRUE_WAIT(!_vehicle->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_SET_CAMERA_ZOOM), TestTimeout::mediumMs());
    QVERIFY(clock.advanceBy(VehicleCameraControl::kSettingsRefresh));
    QVERIFY_TRUE_WAIT(settingsRequestCount() == baseline + 4, TestTimeout::mediumMs());
    QCOMPARE(clock.pendingCount(), 0);
    QVERIFY(clock.advanceBy(5 * VehicleCameraControl::kContinuousZoomRefresh));
    TestFixtures::deliverPendingMessages(*_mockLink);
    QCOMPARE(settingsRequestCount(), baseline + 4);
}

void VehicleCameraControlTest::_testZoomCommandNotDroppedWhilePreviousPending()
{
    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraZoomPendingTest"));
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraCaptureImage(true);
    mockConfig->setCameraHasBasicZoom(true);

    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));

    MavlinkCameraControlInterface* const camera = _firstCamera();
    QVERIFY2(camera, "Camera 1 (MAV_COMP_ID_CAMERA) not found in camera list");
    QVERIFY(camera->hasZoom());
    QTRY_VERIFY(!_vehicle->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_SET_CAMERA_ZOOM));

    const auto zoomCommandCount = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_SET_CAMERA_ZOOM, MAV_COMP_ID_CAMERA); };
    const int baseline = zoomCommandCount();

    // A hold released before the camera has answered the start of its continuous zoom
    camera->startZoom(1);
    QVERIFY(_vehicle->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_SET_CAMERA_ZOOM));
    camera->stopZoom();

    QTRY_COMPARE_WITH_TIMEOUT(zoomCommandCount(), baseline + 2, TestTimeout::longMs());
    mavlink_message_t message{};
    QVERIFY(_mockLink->lastReceivedMavCommand(MAV_CMD_SET_CAMERA_ZOOM, message));
    mavlink_command_long_t command{};
    mavlink_msg_command_long_decode(&message, &command);
    QCOMPARE(static_cast<int>(command.param1), static_cast<int>(ZOOM_TYPE_CONTINUOUS));
    QCOMPARE(command.param2, 0.0f);
}

void VehicleCameraControlTest::_testExtraStreamsStartAndStop()
{
    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraExtraStreamsTest"));
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraHasVideoStream(true);

    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));

    MavlinkCameraControlInterface* const camera = _firstCamera();
    QVERIFY2(camera, "Camera 1 (MAV_COMP_ID_CAMERA) not found in camera list");
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    // The mock camera advertises its streams 1 and 2.
    QVERIFY_TRUE_WAIT(camera->streamLabels().size() == 2, TestTimeout::longMs());
    QCOMPARE(camera->currentStream(), 0);

    const auto transmitted = [this](uint8_t streamId) { return _mockLink->cameraStreamTransmitted(MAV_COMP_ID_CAMERA, streamId); };
    const auto started = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_START_STREAMING, MAV_COMP_ID_CAMERA); };
    const auto stopped = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_STOP_STREAMING, MAV_COMP_ID_CAMERA); };
    // QGC requests a stream's status with REQUEST_MESSAGE or the deprecated command, in turn.
    const auto statusRequests = [this] {
        return _mockLink->receivedRequestMessageCount(MAV_COMP_ID_CAMERA, MAVLINK_MSG_ID_VIDEO_STREAM_STATUS) +
            _mockLink->receivedMavCommandCount(MAV_CMD_REQUEST_VIDEO_STREAM_STATUS, MAV_COMP_ID_CAMERA);
    };

    // A camera transmits its first stream, the current one, without being asked.
    QCOMPARE(started(), 0);
    QVERIFY(transmitted(1));
    QVERIFY(!transmitted(2));

    // A stream shown besides the current one is started.
    camera->setExtraStreams({2});
    QVERIFY_TRUE_WAIT(transmitted(2), TestTimeout::mediumMs());
    QCOMPARE(started(), 1);
    QCOMPARE(stopped(), 0);

    // It becomes the current stream while the former one stays on display, as whoever displays the streams says when
    // told of the change: the camera is asked to stop or start neither. The request for the new current stream's
    // status follows any such command.
    const QMetaObject::Connection display = connect(cameraManager, &QGCCameraManager::streamChanged, camera, [camera] { camera->setExtraStreams({1}); });
    const int statusRequestsBefore = statusRequests();
    camera->setCurrentStream(1);
    QVERIFY_TRUE_WAIT(statusRequests() > statusRequestsBefore, TestTimeout::mediumMs());
    QVERIFY(disconnect(display));
    QCOMPARE(started(), 1);
    QCOMPARE(stopped(), 0);
    QVERIFY(transmitted(1));
    QVERIFY(transmitted(2));

    // The former stream leaves the display: it is stopped.
    camera->setExtraStreams({});
    QVERIFY_TRUE_WAIT(!transmitted(1), TestTimeout::mediumMs());
    QVERIFY(transmitted(2));
    QCOMPARE(started(), 1);

    // With no other stream on display, a change of the current stream stops the old one and starts the new one.
    camera->setCurrentStream(0);
    QVERIFY_TRUE_WAIT(transmitted(1) && !transmitted(2), TestTimeout::mediumMs());
    QCOMPARE(started(), 2);
    QCOMPARE(stopped(), 2);

    // Leaving the vehicle stops the extra stream and then the current one, and coming back to it starts them again:
    // each time two commands of one kind. The vehicle refuses a command while the camera has yet to answer the same
    // one, so the second waits for the first's answer.
    camera->setExtraStreams({2});
    QVERIFY_TRUE_WAIT(transmitted(2), TestTimeout::mediumMs());
    camera->setExtraStreams({});
    camera->stopStream();
    QVERIFY_TRUE_WAIT(!transmitted(1) && !transmitted(2), TestTimeout::mediumMs());
    camera->resumeStream();
    camera->setExtraStreams({2});
    QVERIFY_TRUE_WAIT(transmitted(1) && transmitted(2), TestTimeout::mediumMs());
    QCOMPARE(started(), 5);
    QCOMPARE(stopped(), 4);

    // A camera told to stop before its stream is known, as one found while the video is off, is asked to stop the
    // stream once it is announced, since it transmits its first stream without being asked. The mock vehicle's
    // second camera has no stream of its own, and denies the command.
    MavlinkCameraControlInterface* lateCamera = nullptr;
    for (int i = 0; i < cameraManager->cameras()->count(); i++) {
        auto* const candidate = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
        if (candidate && (candidate->compID() == MAV_COMP_ID_CAMERA2)) {
            lateCamera = candidate;
        }
    }
    QVERIFY(lateCamera);
    QVERIFY(lateCamera->streamLabels().isEmpty());
    lateCamera->stopStream();
    mavlink_video_stream_information_t announced{};
    announced.stream_id = 1;
    announced.count = 1;
    announced.type = VIDEO_STREAM_TYPE_RTPUDP;
    announced.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
    qstrncpy(announced.name, "Late", sizeof(announced.name));
    qstrncpy(announced.uri, "udp://127.0.0.1:5610", sizeof(announced.uri));
    lateCamera->handleVideoStreamInformation(announced);
    QVERIFY_TRUE_WAIT(_mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_STOP_STREAMING, MAV_COMP_ID_CAMERA2) == 1, TestTimeout::mediumMs());
    QCOMPARE(_mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_START_STREAMING, MAV_COMP_ID_CAMERA2), 0);
}

void VehicleCameraControlTest::_testTrackingState()
{
    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraTrackingTest"));
    mockConfig->setEnableCamera(true);
    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));
    MavlinkCameraControlInterface* const camera = _firstCamera();
    QVERIFY(camera);
    QVERIFY(camera->supportsTrackingPoint());
    QSignalSpy lostSpy(camera, &MavlinkCameraControlInterface::trackingLost);
    const auto stops = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_CAMERA_STOP_TRACKING); };
    const auto report = [camera](uint8_t trackingStatus) {
        mavlink_camera_tracking_image_status_t status{};
        status.tracking_status = trackingStatus;
        status.tracking_mode = CAMERA_TRACKING_MODE_POINT;
        status.point_x = 0.5f;
        status.point_y = 0.5f;
        status.radius = 0.1f;
        camera->handleTrackingImageStatus(status);
    };
    const auto track = [camera] {
        camera->toggleTracking();
        camera->startTrackingPoint(QPointF(0.5, 0.5), 0.1);
        QVERIFY_TRUE_WAIT(camera->trackingImageIsActive(), TestTimeout::mediumMs());
    };

    // Giving up on choosing a target has nothing to stop.
    camera->toggleTracking();
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_CHOOSING);
    camera->toggleTracking();
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
    QCOMPARE(stops(), 0);

    // Until the camera accepts the target, a lost one is the target before.
    camera->toggleTracking();
    camera->startTrackingPoint(QPointF(0.5, 0.5), 0.1);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_ACTIVE);
    report(CAMERA_TRACKING_STATUS_FLAGS_ERROR);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_ACTIVE);
    QVERIFY_TRUE_WAIT(camera->trackingImageIsActive(), TestTimeout::mediumMs());

    // A hidden target is still tracked.
    report(CAMERA_TRACKING_STATUS_FLAGS_ACTIVE | CAMERA_TRACKING_STATUS_FLAGS_COASTING);
    QVERIFY(camera->trackingImageIsActive());

    camera->toggleTracking();
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
    QVERIFY(!camera->trackingImageIsActive());
    QVERIFY_TRUE_WAIT(stops() == 1, TestTimeout::mediumMs());
    QCOMPARE(lostSpy.count(), 0);

    // A lost target ends the tracking, and so does a camera that stopped by itself.
    QVERIFY_NO_FAILURE(track());
    report(CAMERA_TRACKING_STATUS_FLAGS_ERROR);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
    QVERIFY(!camera->trackingImageIsActive());
    QCOMPARE(lostSpy.count(), 1);
    QVERIFY_TRUE_WAIT(stops() == 2, TestTimeout::mediumMs());

    QVERIFY_NO_FAILURE(track());
    report(CAMERA_TRACKING_STATUS_FLAGS_IDLE);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
    QCOMPARE(lostSpy.count(), 1);
    QVERIFY_TRUE_WAIT(stops() == 3, TestTimeout::mediumMs());

    // Pointing the gimbal at a location ends it as well.
    QVERIFY_NO_FAILURE(track());
    QVERIFY_TRUE_WAIT(!qIsNaN(_vehicle->homePosition().altitude()), TestTimeout::mediumMs());
    QVERIFY(_vehicle->guidedModeROI(_vehicle->homePosition(), 0));
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
    QVERIFY_TRUE_WAIT(stops() == 4, TestTimeout::mediumMs());

    // Another current camera ends the choice of a target for this one, and not its tracking.
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    QVERIFY_TRUE_WAIT(cameraManager->cameras()->count() > 1, TestTimeout::longMs());
    const int index = cameraManager->cameras()->indexOf(camera);
    cameraManager->setCurrentCamera(index);
    camera->toggleTracking();
    cameraManager->setCurrentCamera(index == 0 ? 1 : 0);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
    cameraManager->setCurrentCamera(index);
    QVERIFY_NO_FAILURE(track());
    cameraManager->setCurrentCamera(index == 0 ? 1 : 0);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_ACTIVE);
    camera->stopTracking();
    QVERIFY_TRUE_WAIT(!_vehicle->isMavCommandPending(camera->compID(), MAV_CMD_CAMERA_STOP_TRACKING), TestTimeout::mediumMs());

    // A camera that refuses the target tracks none.
    camera->toggleTracking();
    camera->startTrackingPoint(QPointF(0.5, 0.5), 0.1);
    emit _vehicle->mavCommandResult(_vehicle->id(), camera->compID(), MAV_CMD_CAMERA_TRACK_POINT, MAV_RESULT_DENIED, 0);
    QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
}

void VehicleCameraControlTest::_testFieldOfView()
{
    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraFieldOfViewTest"));
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraHasVideoStream(true);
    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));
    MavlinkCameraControlInterface* const camera = _firstCamera();
    QVERIFY(camera);
    QVERIFY_TRUE_WAIT(camera->currentStreamInstance(), TestTimeout::longMs());

    const auto report = [camera](float hfov, float vfov, uint8_t streamId = 0) {
        mavlink_camera_fov_status_t status{};
        status.hfov = hfov;
        status.vfov = vfov;
        status.stream_id = streamId;
        camera->handleCameraFovStatus(status);
    };
    const auto compareFieldOfView = [camera](double width, double height) {
        const QSizeF fov = camera->fieldOfView(camera->currentStreamInstance());
        QCOMPARE_LT(qAbs(fov.width() - width), 0.01);
        QCOMPARE_LT(qAbs(fov.height() - height), 0.01);
    };

    // The stream's own is used until the camera reports one, which has no height: that follows from the 16:9 picture.
    mavlink_video_stream_information_t stream{};
    stream.stream_id = camera->currentStreamInstance()->streamID();
    stream.count = 1;
    stream.type = VIDEO_STREAM_TYPE_RTPUDP;
    stream.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
    stream.resolution_h = 1920;
    stream.resolution_v = 1080;
    qstrncpy(stream.uri, "udp://127.0.0.1:5610", sizeof(stream.uri));
    camera->handleVideoStreamInformation(stream);
    QVERIFY(camera->fieldOfView(camera->currentStreamInstance()).isEmpty());
    stream.hfov = 90;
    camera->handleVideoStreamInformation(stream);
    QVERIFY_NO_FAILURE(compareFieldOfView(90.0, 58.72));

    // Both angles as the camera reports them, for the current stream rather than for all, and not another stream's.
    report(40.0f, 30.0f);
    QVERIFY_NO_FAILURE(compareFieldOfView(40.0, 30.0));
    report(10.0f, 8.0f, stream.stream_id + 1);
    QVERIFY_NO_FAILURE(compareFieldOfView(40.0, 30.0));
    report(20.0f, 15.0f, stream.stream_id);
    QVERIFY_NO_FAILURE(compareFieldOfView(20.0, 15.0));

    // A thermal picture has a lens of its own, which one report for every stream isn't of.
    mavlink_video_stream_information_t thermal = stream;
    thermal.stream_id = stream.stream_id + 2;
    thermal.flags |= VIDEO_STREAM_STATUS_FLAGS_THERMAL;
    thermal.hfov = 24;
    const QGCVideoStreamInfo thermalInfo(thermal);
    QCOMPARE(camera->fieldOfView(&thermalInfo).width(), 24.0);
    report(12.0f, 9.0f, thermal.stream_id);
    QCOMPARE(camera->fieldOfView(&thermalInfo), QSizeF(12.0, 9.0));

    // Unknown again
    report(qQNaN(), qQNaN(), stream.stream_id);
    report(qQNaN(), qQNaN());
    QVERIFY_NO_FAILURE(compareFieldOfView(90.0, 58.72));
}

void VehicleCameraControlTest::_testThermalStreamIsOneToSelect_data()
{
    QTest::addColumn<MockConfiguration::CameraThermalStream>("thermalStream");
    QTest::addColumn<int>("thermalCompId");
    QTest::addColumn<int>("thermalStreamId");

    QTest::newRow("beside a camera's visible-light stream") << MockConfiguration::CameraThermalStreamSecondStream << static_cast<int>(MAV_COMP_ID_CAMERA) << 2;
    // As mavlink-camera-manager advertises it, which also sends no stream count.
    QTest::newRow("a camera's only stream") << MockConfiguration::CameraThermalStreamSecondCamera << static_cast<int>(MAV_COMP_ID_CAMERA2) << 1;
}

void VehicleCameraControlTest::_testThermalStreamIsOneToSelect()
{
    QFETCH(MockConfiguration::CameraThermalStream, thermalStream);
    QFETCH(int, thermalCompId);
    QFETCH(int, thermalStreamId);

    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraThermalStreamTest"));
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraHasVideoStream(true);
    mockConfig->setCameraThermalStream(thermalStream);

    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));

    MavlinkCameraControlInterface* const firstCamera = _firstCamera();
    QVERIFY2(firstCamera, "Camera 1 (MAV_COMP_ID_CAMERA) not found in camera list");
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    MavlinkCameraControlInterface* thermalCamera = nullptr;
    for (int i = 0; i < cameraManager->cameras()->count(); i++) {
        auto* const candidate = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
        if (candidate && (candidate->compID() == thermalCompId)) {
            thermalCamera = candidate;
        }
    }
    QVERIFY(thermalCamera);
    const bool besideAnother = (thermalCamera == firstCamera);
    QVERIFY_TRUE_WAIT((firstCamera->selectableStreams().size() == (besideAnother ? 2 : 1)) && !thermalCamera->selectableStreams().isEmpty(), TestTimeout::longMs());
    QGCVideoStreamInfo* const thermal = thermalCamera->selectableStreams().last();
    QVERIFY(thermal->isThermal());
    QCOMPARE(thermal->streamID(), thermalStreamId);
    QCOMPARE(thermalCamera->streamLabels().last(), thermal->name());

    const auto transmitted = [this, thermalCompId, thermalStreamId] {
        return _mockLink->cameraStreamTransmitted(static_cast<uint8_t>(thermalCompId), static_cast<uint8_t>(thermalStreamId));
    };
    const auto stopped = [this, thermalCompId] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_STOP_STREAMING, thermalCompId); };

    // A camera's first stream in visible light is the current one, and a thermal one where there is no other.
    QCOMPARE(thermalCamera->currentStream(), 0);
    QCOMPARE(thermalCamera->currentStreamInstance() == thermal, !besideAnother);
    if (besideAnother) {
        // The camera is asked for it while it is named as a stream on display, and while it is the current one.
        QVERIFY(!transmitted());
        thermalCamera->setExtraStreams({static_cast<quint8>(thermalStreamId)});
        QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());
        thermalCamera->setExtraStreams({});
        QVERIFY_TRUE_WAIT(!transmitted(), TestTimeout::mediumMs());
        QCOMPARE(stopped(), 1);
        thermalCamera->setCurrentStream(1);
        QCOMPARE(thermalCamera->currentStreamInstance(), thermal);
    }
    // The current stream is asked for where the camera doesn't say that it transmits it.
    QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());
}

void VehicleCameraControlTest::_testSelectableStreams()
{
    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraSelectableStreamsTest"));
    mockConfig->setEnableCamera(true);
    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));

    // The mock vehicle's second camera has no streams of its own.
    QmlObjectListModel* const cameras = _vehicle->cameraManager()->cameras();
    QVERIFY_TRUE_WAIT(cameras->count() >= 2, TestTimeout::longMs());
    MavlinkCameraControlInterface* camera = nullptr;
    for (int i = 0; i < cameras->count(); i++) {
        auto* const candidate = cameras->value<MavlinkCameraControlInterface*>(i);
        if (candidate && (candidate->compID() == MAV_COMP_ID_CAMERA2)) {
            camera = candidate;
        }
    }
    QVERIFY(camera);
    QVERIFY(camera->selectableStreams().isEmpty());
    const auto announce = [camera](uint8_t id, const char* name, uint8_t type, uint16_t flags) {
        mavlink_video_stream_information_t info{};
        info.stream_id = id;
        info.count = 5;
        info.type = type;
        info.flags = flags;
        qstrncpy(info.name, name, sizeof(info.name));
        qstrncpy(info.uri, "rtsp://127.0.0.1/stream", sizeof(info.uri));
        camera->handleVideoStreamInformation(info);
    };
    const auto currentName = [camera] { return camera->currentStreamInstance() ? camera->currentStreamInstance()->name() : QString(); };

    // A stream QGC has no receiver for, as a camera's raw thermal data under a type of its own, is none to select.
    announce(1, "Raw", 200, VIDEO_STREAM_STATUS_FLAGS_THERMAL);
    QCOMPARE(camera->streams()->count(), 1);
    QVERIFY(camera->selectableStreams().isEmpty());
    QVERIFY(!camera->currentStreamInstance());

    // Every thermal stream is, after those in visible light, the first of which is the default whenever it is announced.
    // Streams of the same name are different ones.
    announce(2, "Thermal", VIDEO_STREAM_TYPE_RTSP, VIDEO_STREAM_STATUS_FLAGS_THERMAL);
    announce(3, "Thermal", VIDEO_STREAM_TYPE_RTSP, VIDEO_STREAM_STATUS_FLAGS_THERMAL);
    QCOMPARE(currentName(), QStringLiteral("Thermal"));
    announce(4, "Wide", VIDEO_STREAM_TYPE_RTSP, VIDEO_STREAM_STATUS_FLAGS_RUNNING);
    QCOMPARE(camera->streamLabels(), QStringList({QStringLiteral("Wide"), QStringLiteral("Thermal"), QStringLiteral("Thermal")}));
    QCOMPARE(currentName(), QStringLiteral("Wide"));

    // The stream that was selected stays the current one when another gets a place before it.
    camera->setCurrentStream(2);
    QCOMPARE(camera->currentStreamInstance()->streamID(), 3);
    const QSignalSpy currentStreamSpy(camera, &MavlinkCameraControlInterface::currentStreamChanged);
    announce(5, "Zoom", VIDEO_STREAM_TYPE_RTSP, VIDEO_STREAM_STATUS_FLAGS_RUNNING);
    QCOMPARE(camera->currentStream(), 3);
    QCOMPARE(currentStreamSpy.count(), 1);
    QCOMPARE(camera->currentStreamInstance()->streamID(), 3);
}

void VehicleCameraControlTest::_testStreamAnnouncedAnewIsUpdated()
{
    auto* mockConfig = newMockConfiguration(QStringLiteral("CameraStreamAnnouncedAnewTest"));
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraHasVideoStream(true);

    QVERIFY_NO_FAILURE(_connectVehicle(mockConfig));

    MavlinkCameraControlInterface* const camera = _firstCamera();
    QVERIFY2(camera, "Camera 1 (MAV_COMP_ID_CAMERA) not found in camera list");
    QVERIFY_TRUE_WAIT(camera->streamLabels().size() == 2, TestTimeout::longMs());
    QGCVideoStreamInfo* const stream = camera->currentStreamInstance();
    QVERIFY(stream);

    // As a camera whose stream was set up anew announces it: the same stream, elsewhere and under another name.
    mavlink_video_stream_information_t moved{};
    moved.stream_id = stream->streamID();
    moved.count = 2;
    moved.type = VIDEO_STREAM_TYPE_RTSP;
    moved.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
    moved.encoding = stream->encoding();
    moved.resolution_h = static_cast<uint16_t>(stream->resolution().width());
    moved.resolution_v = static_cast<uint16_t>(stream->resolution().height());
    qstrncpy(moved.name, "Moved", sizeof(moved.name));
    qstrncpy(moved.uri, "rtsp://127.0.0.1:8554/moved", sizeof(moved.uri));

    QSignalSpy infoSpy(stream, &QGCVideoStreamInfo::infoChanged);
    QSignalSpy labelsSpy(camera, &MavlinkCameraControlInterface::streamLabelsChanged);
    camera->handleVideoStreamInformation(moved);
    QCOMPARE(infoSpy.count(), 1);
    QCOMPARE(labelsSpy.count(), 1);
    // The stream whoever plays it holds, which is still the current one under its new name.
    QCOMPARE(camera->currentStreamInstance(), stream);
    QCOMPARE(stream->uri(), QStringLiteral("rtsp://127.0.0.1:8554/moved"));
    QCOMPARE(camera->streamLabels().first(), QStringLiteral("Moved"));
    QCOMPARE(camera->streamLabels().size(), 2);
}

UT_REGISTER_TEST(VehicleCameraControlTest)
