#include "FlyViewCameraCaptureUITest.h"

#include <QtCore/QRegularExpression>
#include <QtTest/QTest>

#include "MAVLinkLib.h"
#include "MavlinkCameraControlInterface.h"
#include "MockLink.h"
#include "QGCCameraManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(FlyViewCameraCaptureUITest)

void FlyViewCameraCaptureUITest::_testTimelapseShutterStopsCapture()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QVERIFY(cameraManager);

                        auto findCamera = [cameraManager]() -> MavlinkCameraControlInterface* {
                            for (int i = 0; i < cameraManager->cameras()->count(); i++) {
                                auto* const cam = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
                                if (cam && (cam->compID() == MAV_COMP_ID_CAMERA)) {
                                    return cam;
                                }
                            }
                            return nullptr;
                        };
                        MavlinkCameraControlInterface* camera = nullptr;
                        QVERIFY_TRUE_WAIT((camera = findCamera()) != nullptr, TestTimeout::longMs());
                        QVERIFY(camera->canTakePhoto());
                        QVERIFY_TRUE_WAIT(camera->capturePhotosState() == MavlinkCameraControlInterface::CapturePhotosStateIdle, TestTimeout::longMs());

                        cameraManager->setCurrentCamera(cameraManager->cameras()->indexOf(camera));
                        QCOMPARE(cameraManager->currentCameraInstance(), camera);

                        // Mock camera 1 starts in video mode; the shutter button is only shown in photo mode
                        // The mode button takes a click beside its icon as well.
                        QVERIFY(clickItemFraction(QStringLiteral("photoVideoControl_photoModeButton"), 0.5, 0.1));
                        QVERIFY_TRUE_WAIT(camera->cameraMode() == MavlinkCameraControlInterface::CAM_MODE_PHOTO, TestTimeout::mediumMs());

                        camera->setPhotoCaptureMode(MavlinkCameraControlInterface::PHOTO_CAPTURE_TIMELAPSE);
                        camera->setPhotoLapse(1.0);
                        camera->setPhotoLapseCount(0);

                        const QString buttonName = QStringLiteral("photoVideoControl_photoCaptureButton");
                        QVERIFY2(findVisibleItem(_rootItem, buttonName), "Photo capture button never became visible");

                        auto startCount = [&mockLink] { return mockLink->receivedMavCommandCount(MAV_CMD_IMAGE_START_CAPTURE, MAV_COMP_ID_CAMERA); };
                        auto stopCount = [&mockLink] { return mockLink->receivedMavCommandCount(MAV_CMD_IMAGE_STOP_CAPTURE, MAV_COMP_ID_CAMERA); };
                        QCOMPARE(startCount(), 0);
                        QCOMPARE(stopCount(), 0);

                        QVERIFY(clickItemFraction(buttonName, 0.5, 0.5));
                        QVERIFY_TRUE_WAIT(startCount() == 1, TestTimeout::mediumMs());
                        // Camera broadcasts CAMERA_IMAGE_CAPTURED per interval shot, which drives the photo counter
                        QVERIFY_TRUE_WAIT(vehicle->cameraTriggerPoints()->count() >= 1, TestTimeout::mediumMs());

                        // Second click while the interval capture is running must stop it
                        QVERIFY(clickItemFraction(buttonName, 0.5, 0.5));
                        QVERIFY_TRUE_WAIT(stopCount() == 1, TestTimeout::mediumMs());
                        QVERIFY_TRUE_WAIT(camera->capturePhotosState() == MavlinkCameraControlInterface::CapturePhotosStateIdle, TestTimeout::mediumMs());
                    });
}

void FlyViewCameraCaptureUITest::_testTitleTellsCamerasOfOneModelApart()
{
    // Nothing answers what the vehicle asks of the camera added here.
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QVERIFY(cameraManager);
                        const QString model = QStringLiteral("MockCam 1");
                        QTRY_VERIFY_WITH_TIMEOUT(cameraManager->cameraLabels().contains(model), TestTimeout::longMs());

                        constexpr uint8_t kTwinCompId = MAV_COMP_ID_CAMERA6;
                        mavlink_message_t heartbeat{};
                        (void) mavlink_msg_heartbeat_pack_chan(
                            vehicle->id(), kTwinCompId, mockLink->mavlinkChannel(), &heartbeat, MAV_TYPE_CAMERA, MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
                        mockLink->respondWithMavlinkMessage(heartbeat);
                        QTRY_VERIFY_WITH_TIMEOUT(cameraManager->findCameraStruct(kTwinCompId) != nullptr, TestTimeout::mediumMs());

                        mavlink_camera_information_t information{};
                        (void) qstrncpy(reinterpret_cast<char*>(information.model_name), qPrintable(model), sizeof(information.model_name));
                        information.flags = CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
                        mavlink_message_t informationMessage{};
                        (void) mavlink_msg_camera_information_encode_chan(vehicle->id(), kTwinCompId, mockLink->mavlinkChannel(), &informationMessage, &information);
                        mockLink->respondWithMavlinkMessage(informationMessage);

                        const QString titleName = QStringLiteral("photoVideoControl_cameraName");
                        for (const int compId : {static_cast<int>(MAV_COMP_ID_CAMERA), static_cast<int>(kTwinCompId)}) {
                            const QString label = QStringLiteral("%1 (%2)").arg(model).arg(compId);
                            QTRY_VERIFY_WITH_TIMEOUT(cameraManager->cameraLabels().contains(label), TestTimeout::mediumMs());
                            cameraManager->setCurrentCamera(static_cast<int>(cameraManager->cameraLabels().indexOf(label)));
                            QVERIFY(verifyText(titleName, label, QStringLiteral("current camera %1").arg(compId)));
                        }
                    });
}
