#include "CameraControlsTest.h"

#include <utility>

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "CameraTestHelpers.h"
#include "Fact.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "SettingsManager.h"

UT_REGISTER_TEST(CameraControlsTest)

namespace {

constexpr const char* kPhotoVideoControlQml = R"(
import QGroundControl.FlightMap

PhotoVideoControl { cameraStripShown: true }
)";

/// Beside the capture controls, for the tests that show both
constexpr const char* kCameraPanelQml = R"(
import QGroundControl.FlightMap

CameraPanel { x: 200 }
)";

constexpr const char* kZoomStripQml = R"(
import QGroundControl.FlyView

FlyViewCameraStrip { showZoom: true }
)";

}  // namespace

void CameraControlsTest::_connect(MockConfiguration::Options options)
{
    _connectMockLink(MAV_AUTOPILOT_PX4, MockConfiguration::FailNone, options);
}

void CameraControlsTest::_showPanel()
{
    // Tall enough for a camera with a definition, whose panel scrolls in the application
    QVERIFY(showQml(QByteArray(kCameraPanelQml), {}, QSize(900, 2000)));
}

void CameraControlsTest::_testTimelapseShutterStopsCapture()
{
    QVERIFY_NO_FAILURE(_connect(MockConfiguration::OptionEnableCamera));
    MavlinkCameraControlInterface* const camera = CameraTest::selectCamera(_vehicle);
    QVERIFY(camera);
    QVERIFY(camera->canTakePhoto());
    QVERIFY_TRUE_WAIT(camera->capturePhotosState() == MavlinkCameraControlInterface::CapturePhotosStateIdle, TestTimeout::longMs());

    QVERIFY(showQml(QByteArray(kPhotoVideoControlQml)));
    QVERIFY_NO_FAILURE(_showPanel());

    // Mock camera 1 starts in video mode; the shutter button is only shown in photo mode
    // The mode button takes a click beside its icon as well.
    QVERIFY(clickItemFraction(QStringLiteral("photoVideoControl_photoModeButton"), 0.5, 0.1));
    QVERIFY_TRUE_WAIT(camera->cameraMode() == MavlinkCameraControlInterface::CAM_MODE_PHOTO, TestTimeout::mediumMs());

    const QString intervalName = QStringLiteral("cameraSetting_slider_photoLapse");
    QVERIFY(!visibleItem(intervalName, 0));
    QVERIFY(clickButton(QStringLiteral("cameraPanel_timeLapseSwitch")));
    QTRY_COMPARE(camera->photoCaptureMode(), MavlinkCameraControlInterface::PHOTO_CAPTURE_TIMELAPSE);
    QVERIFY(visibleItem(intervalName));

    const QString buttonName = QStringLiteral("photoVideoControl_photoCaptureButton");
    QVERIFY2(visibleItem(buttonName), "Photo capture button never became visible");

    auto startCount = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_IMAGE_START_CAPTURE, MAV_COMP_ID_CAMERA); };
    auto stopCount = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_IMAGE_STOP_CAPTURE, MAV_COMP_ID_CAMERA); };
    QCOMPARE(startCount(), 0);
    QCOMPARE(stopCount(), 0);

    QVERIFY(clickItemFraction(buttonName, 0.5, 0.5));
    QVERIFY_TRUE_WAIT(startCount() == 1, TestTimeout::mediumMs());
    // Camera broadcasts CAMERA_IMAGE_CAPTURED per interval shot, which drives the photo counter
    QVERIFY_TRUE_WAIT(_vehicle->cameraTriggerPoints()->count() >= 1, TestTimeout::mediumMs());

    // Second click while the interval capture is running must stop it
    QVERIFY(clickItemFraction(buttonName, 0.5, 0.5));
    QVERIFY_TRUE_WAIT(stopCount() == 1, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(camera->capturePhotosState() == MavlinkCameraControlInterface::CapturePhotosStateIdle, TestTimeout::mediumMs());
}

void CameraControlsTest::_testTitleTellsCamerasOfOneModelApart()
{
    // Nothing answers what the vehicle asks of the camera added here.
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));

    QVERIFY_NO_FAILURE(_connect(MockConfiguration::OptionEnableCamera));
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    QVERIFY(cameraManager);
    const QString model = QStringLiteral("MockCam 1");
    QTRY_VERIFY_WITH_TIMEOUT(cameraManager->cameraLabels().contains(model), TestTimeout::longMs());

    constexpr uint8_t kTwinCompId = MAV_COMP_ID_CAMERA6;
    mavlink_message_t heartbeat{};
    (void) mavlink_msg_heartbeat_pack_chan(_vehicle->id(), kTwinCompId, _mockLink->mavlinkChannel(), &heartbeat, MAV_TYPE_CAMERA, MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
    _mockLink->respondWithMavlinkMessage(heartbeat);
    QTRY_VERIFY_WITH_TIMEOUT(cameraManager->findCameraStruct(kTwinCompId) != nullptr, TestTimeout::mediumMs());

    mavlink_camera_information_t information{};
    (void) qstrncpy(reinterpret_cast<char*>(information.model_name), qPrintable(model), sizeof(information.model_name));
    information.flags = CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    mavlink_message_t informationMessage{};
    (void) mavlink_msg_camera_information_encode_chan(_vehicle->id(), kTwinCompId, _mockLink->mavlinkChannel(), &informationMessage, &information);
    _mockLink->respondWithMavlinkMessage(informationMessage);

    QVERIFY(showQml(QByteArray(kPhotoVideoControlQml)));
    const QString titleName = QStringLiteral("photoVideoControl_cameraName");
    for (const int compId : {static_cast<int>(MAV_COMP_ID_CAMERA), static_cast<int>(kTwinCompId)}) {
        const QString label = QStringLiteral("%1 (%2)").arg(model).arg(compId);
        QTRY_VERIFY_WITH_TIMEOUT(cameraManager->cameraLabels().contains(label), TestTimeout::mediumMs());
        cameraManager->setCurrentCamera(static_cast<int>(cameraManager->cameraLabels().indexOf(label)));
        QVERIFY(verifyText(titleName, label, QStringLiteral("current camera %1").arg(compId)));
    }
}

void CameraControlsTest::_testCameraSettingSliderShowsCurrentValue()
{
    // The downloaded camera definition is cached there: a fresh folder has it come over MAVLink FTP each time
    SettingsManager::instance()->appSettings()->savePath()->setRawValue(tempDirPath());

    QVERIFY_NO_FAILURE(_connect(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionCameraDefinition));
    MavlinkCameraControlInterface* const camera = CameraTest::selectCamera(_vehicle);
    QVERIFY(camera);
    QVERIFY_TRUE_WAIT(camera->paramComplete(), TestTimeout::longMs());
    const QString settingName = QStringLiteral("IMG_CONTRAST");
    Fact* const contrast = camera->getFact(settingName);
    QVERIFY(contrast);

    QVERIFY_NO_FAILURE(_showPanel());
    const QString sliderName = CameraPanelItems::settingName(QStringLiteral("slider"), settingName);
    QQuickItem* const slider = visibleItem(sliderName);
    QVERIFY(slider);
    const auto valueText = [slider] { return slider->property("valueText").toString(); };
    QTRY_COMPARE(valueText(), QStringLiteral("50"));

    const QString calibrationName = CameraPanelItems::settingName(QStringLiteral("textField"), QStringLiteral("CAL_ID"));
    // One with too many steps to pick a value with a slider is typed in instead
    QVERIFY(visibleItem(calibrationName));
    QVERIFY(!visibleItem(CameraPanelItems::settingName(QStringLiteral("slider"), QStringLiteral("CAL_ID")), 0));
    QVERIFY(!visibleItem(CameraPanelItems::settingName(QStringLiteral("textField"), settingName), 0));

    // As when the camera reports a new value
    contrast->containerSetRawValue(30);
    QTRY_COMPARE(valueText(), QStringLiteral("30"));

    // Dragged, the slider shows what letting go sets, and only then sets it
    QVERIFY(waitForItemReady(slider, sliderName));
    const QPoint target = slider->mapToScene(QPointF(slider->width() * 0.9, slider->height() / 2)).toPoint();
    QTest::mousePress(window(), Qt::LeftButton, Qt::NoModifier, target);
    QTRY_COMPARE_GT(valueText().toInt(), 80);
    QCOMPARE(contrast->rawValue().toInt(), 30);
    const QString shownWhilePressed = valueText();
    QTest::mouseRelease(window(), Qt::LeftButton, Qt::NoModifier, target);
    QTRY_COMPARE(contrast->rawValue().toString(), shownWhilePressed);
    QCOMPARE(valueText(), shownWhilePressed);

    // Sorted by its whole name, or else by its prefix
    const std::pair<QString, QString> sections[] = {
        {QStringLiteral("image"), CameraPanelItems::settingName(QStringLiteral("comboBox"), QStringLiteral("CAM_EXPMODE"))},
        {QStringLiteral("image"), sliderName},
        {QStringLiteral("calibration"), calibrationName},
    };
    for (const auto& [section, controlName] : sections) {
        QQuickItem* const sectionItem = visibleItem(QStringLiteral("cameraPanel_section_") + section);
        QVERIFY2(sectionItem && findVisibleItem(sectionItem, controlName), qPrintable(controlName));
    }

    // The other camera has no definition: the panel stays open without the sections
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    QTRY_COMPARE_GT_WITH_TIMEOUT(cameraManager->cameras()->count(), 1, TestTimeout::longMs());
    cameraManager->setCurrentCamera(1);
    for (const auto& [section, controlName] : sections) {
        QTRY_VERIFY(!visibleItem(QStringLiteral("cameraPanel_section_") + section, 0));
    }
    QVERIFY(_panel().page(CameraPanelItems::kCamera, 0));
}

void CameraControlsTest::_testCameraCommandsAskFirst()
{
    QVERIFY_NO_FAILURE(_connect(MockConfiguration::OptionEnableCamera));
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    MavlinkCameraControlInterface* const camera = CameraTest::selectCamera(_vehicle);
    QVERIFY(camera);
    QVERIFY_TRUE_WAIT(camera->storageStatus() == MavlinkCameraControlInterface::STORAGE_READY, TestTimeout::longMs());
    QTRY_COMPARE_GT_WITH_TIMEOUT(cameraManager->cameras()->count(), 1, TestTimeout::longMs());
    QVERIFY_NO_FAILURE(_showPanel());

    struct Command
    {
        QString buttonName;
        QString dialogTitle;
        MAV_CMD command;
    };

    const Command commands[] = {
        {QStringLiteral("cameraPanel_formatButton"), QStringLiteral("Format Camera Storage"), MAV_CMD_STORAGE_FORMAT},
        {QStringLiteral("cameraPanel_resetButton"), QStringLiteral("Reset Camera to Factory Settings"), MAV_CMD_RESET_CAMERA_SETTINGS},
    };
    for (const auto& [buttonName, dialogTitle, command] : commands) {
        const auto sentCount = [this, command](int compId) { return _mockLink->receivedMavCommandCount(command, compId); };
        const auto ask = [this, &buttonName, &dialogTitle] { return clickButton(buttonName) && waitForDialog(dialogTitle); };

        QVERIFY(ask());
        QVERIFY(rejectDialog());
        QTRY_VERIFY(!dialogVisible(dialogTitle));

        // The panel is still open, and only accepting sends the command
        QVERIFY(ask());
        QCOMPARE(sentCount(MAV_COMP_ID_CAMERA), 0);

        // It goes to the camera it was asked for, also when another one is current by then
        cameraManager->setCurrentCamera(1);
        QVERIFY(acceptDialog());
        QTRY_COMPARE(sentCount(MAV_COMP_ID_CAMERA), 1);
        QCOMPARE(sentCount(MAV_COMP_ID_CAMERA2), 0);
        QTRY_VERIFY(!dialogVisible(dialogTitle));
        cameraManager->setCurrentCamera(0);
    }
}

void CameraControlsTest::_testHoldHeadingSwitchFollowsGimbal()
{
    QVERIFY_NO_FAILURE(_connect(MockConfiguration::OptionEnableGimbal));
    GimbalController* const gimbalController = _vehicle->gimbalController();
    QTRY_VERIFY_WITH_TIMEOUT(gimbalController->activeGimbal(), TestTimeout::longMs());
    const Gimbal* const gimbal = gimbalController->activeGimbal();
    gimbalController->acquireGimbalControl();
    QTRY_VERIFY_WITH_TIMEOUT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

    QVERIFY_NO_FAILURE(_showPanel());
    QVERIFY(_panel().openTab(CameraPanelItems::kGimbal));
    const QString switchName = QStringLiteral("cameraPanel_holdHeadingSwitch");
    const QQuickItem* const holdHeading = visibleItem(switchName);
    QVERIFY(holdHeading);
    const bool initialYawLock = gimbal->yawLock();
    QCOMPARE(holdHeading->property("checked").toBool(), initialYawLock);

    for (const bool yawLock : {!initialYawLock, initialYawLock}) {
        QVERIFY(clickButton(switchName));
        QTRY_COMPARE_WITH_TIMEOUT(gimbal->yawLock(), yawLock, TestTimeout::mediumMs());
        QCOMPARE(holdHeading->property("checked").toBool(), yawLock);
    }

    // Also when changed elsewhere, such as from a joystick
    gimbalController->setGimbalYawLock(!initialYawLock);
    QTRY_COMPARE_WITH_TIMEOUT(holdHeading->property("checked").toBool(), !initialYawLock, TestTimeout::mediumMs());
}

void CameraControlsTest::_testZoomButtonTapStepsAndHoldZoomsContinuously_data()
{
    QTest::addColumn<QString>("buttonName");
    QTest::addColumn<float>("direction");
    QTest::newRow("zoom in") << QStringLiteral("cameraZoomInButton") << 1.0f;
    QTest::newRow("zoom out") << QStringLiteral("cameraZoomOutButton") << -1.0f;
}

void CameraControlsTest::_testZoomButtonTapStepsAndHoldZoomsContinuously()
{
    QFETCH(QString, buttonName);
    QFETCH(float, direction);

    QVERIFY_NO_FAILURE(_connect(MockConfiguration::OptionEnableCamera));
    const MavlinkCameraControlInterface* const camera = CameraTest::selectCamera(_vehicle);
    QVERIFY(camera);
    QVERIFY(camera->hasZoom());
    QVERIFY_TRUE_WAIT(qFuzzyCompare(camera->zoomLevel(), 1.0), TestTimeout::longMs());
    QVERIFY(showQml(QByteArray(kZoomStripQml)));
    const QQuickItem* const button = visibleItem(buttonName);
    QVERIFY(button);

    const auto zoomCommandCount = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_SET_CAMERA_ZOOM, MAV_COMP_ID_CAMERA); };
    const int baseline = zoomCommandCount();
    const auto verifyZoomCommand = [&](int count, CAMERA_ZOOM_TYPE type, float value) {
        QTRY_COMPARE_GE_WITH_TIMEOUT(zoomCommandCount(), baseline + count, TestTimeout::mediumMs());
        // The ack sends any queued zoom command, including an unintended step on release.
        QTRY_VERIFY(!_vehicle->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_SET_CAMERA_ZOOM));
        QCOMPARE(zoomCommandCount(), baseline + count);

        mavlink_message_t message{};
        QVERIFY(_mockLink->lastReceivedMavCommand(MAV_CMD_SET_CAMERA_ZOOM, message));
        QCOMPARE(message.msgid, static_cast<uint32_t>(MAVLINK_MSG_ID_COMMAND_LONG));
        mavlink_command_long_t command{};
        mavlink_msg_command_long_decode(&message, &command);
        QCOMPARE(command.param1, static_cast<float>(type));
        QCOMPARE(command.param2, value);
    };

    QVERIFY(clickItemFraction(buttonName, 0.5, 0.5));
    QVERIFY_NO_FAILURE(verifyZoomCommand(1, ZOOM_TYPE_STEP, direction));

    const QPoint center = button->mapToScene(button->boundingRect().center()).toPoint();
    QTest::mousePress(window(), Qt::LeftButton, Qt::NoModifier, center);
    QVERIFY_NO_FAILURE(verifyZoomCommand(2, ZOOM_TYPE_CONTINUOUS, direction));

    QTest::mouseRelease(window(), Qt::LeftButton, Qt::NoModifier, center);
    QVERIFY_NO_FAILURE(verifyZoomCommand(3, ZOOM_TYPE_CONTINUOUS, 0.0f));
}
