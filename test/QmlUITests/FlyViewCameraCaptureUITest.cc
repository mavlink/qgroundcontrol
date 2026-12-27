#include "FlyViewCameraCaptureUITest.h"

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "MAVLinkLib.h"
#include "MavlinkCameraControlInterface.h"
#include "MockLink.h"
#include "QGCCameraManager.h"
#include "SettingsManager.h"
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

void FlyViewCameraCaptureUITest::_testCameraStripShowsCameraStatusAndOpensSettings()
{
    runWithMockLink(
        [] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
        [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
            QGCCameraManager* const cameraManager = vehicle->cameraManager();
            QVERIFY(cameraManager);
            MavlinkCameraControlInterface* camera = nullptr;
            QVERIFY_TRUE_WAIT((camera = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->currentCameraInstance())) && camera->compID() != 0, TestTimeout::longMs());
            QVERIFY_TRUE_WAIT(camera->storageStatus() == MavlinkCameraControlInterface::STORAGE_READY, TestTimeout::longMs());

            const QString freeName = QStringLiteral("flyViewCameraStrip_free");
            const QString batteryName = QStringLiteral("flyViewCameraStrip_battery");
            QVERIFY2(findVisibleItem(_rootItem, freeName), "Camera free storage not shown in the camera strip");
            QVERIFY(verifyText(freeName, camera->storageFreeStr(), QStringLiteral("free storage")));
            const QQuickItem* const battery = findItem(_rootItem, batteryName);
            QVERIFY(battery);
            QVERIFY2(!battery->isVisible(), "Camera battery shown before the camera reported it");

            mavlink_battery_status_t status{};
            // An id of the camera's own: the vehicle's battery 1 is not what is shown
            status.id = 5;
            status.battery_remaining = 64;
            mavlink_message_t message{};
            (void) mavlink_msg_battery_status_encode_chan(vehicle->id(), static_cast<uint8_t>(camera->compID()), mockLink->mavlinkChannel(), &message, &status);
            mockLink->respondWithMavlinkMessage(message);
            QVERIFY_TRUE_WAIT(camera->batteryRemaining() == 64, TestTimeout::mediumMs());
            QTRY_VERIFY(battery->isVisible());
            QVERIFY(verifyText(batteryName, camera->batteryRemainingStr(), QStringLiteral("camera battery")));

            // The camera controls below no longer repeat them
            const QQuickItem* const controlStatus = findItem(_rootItem, QStringLiteral("photoVideoControl_statusInfo"));
            QVERIFY(controlStatus);
            QVERIFY(!controlStatus->isVisible());
            const QQuickItem* const settingsButton = findItem(_rootItem, QStringLiteral("photoVideoControl_settingsButton"));
            QVERIFY(settingsButton);
            QVERIFY2(!settingsButton->isVisible(), "The camera controls still have a settings button");

            QVERIFY(!dialogVisible(QStringLiteral("Settings")));
            QVERIFY(clickButton(freeName));
            QVERIFY2(waitForDialog(QStringLiteral("Settings")), "Clicking the camera strip did not open the camera settings");
            QVERIFY(rejectDialog());
        });
}

void FlyViewCameraCaptureUITest::_testCameraStripOpensSettingsOfCameraWithNothingToShow()
{
    // Without a MAVLink camera the vehicle has QGC's own, which reports no storage, battery, exposure or tracking
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QVERIFY(cameraManager);
                        QTRY_VERIFY(cameraManager->currentCameraInstance());

                        const QString gearName = QStringLiteral("flyViewCameraStrip_settingsIcon");
                        QVERIFY2(findVisibleItem(_rootItem, gearName), "No camera strip to open the camera settings from");
                        QVERIFY(clickButton(gearName));
                        QVERIFY2(waitForDialog(QStringLiteral("Settings")), "Clicking the strip's gear did not open the camera settings");

                        // The camera goes with the vehicle, and so must its settings
                        disconnectMockLink(mockLink);
                        QTRY_VERIFY2(!dialogVisible(QStringLiteral("Settings")), "The camera settings stayed open after the vehicle was lost");
                    });
}

void FlyViewCameraCaptureUITest::_testCameraStripShowsExposureSettingsThatApply()
{
    // The downloaded camera definition is cached there: a fresh folder has it come over MAVLink FTP each time
    SettingsManager::instance()->appSettings()->savePath()->setRawValue(tempDirPath());

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionCameraDefinition); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QVERIFY(cameraManager);
                        MavlinkCameraControlInterface* camera = nullptr;
                        QVERIFY_TRUE_WAIT((camera = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->currentCameraInstance())) && camera->compID() == MAV_COMP_ID_CAMERA,
                                          TestTimeout::longMs());
                        QVERIFY_TRUE_WAIT(camera->paramComplete() && camera->exposureMode(), TestTimeout::longMs());

                        const QStringList names = {QStringLiteral("flyViewCameraStrip_shutterSpeed"), QStringLiteral("flyViewCameraStrip_iso"),
                                                   QStringLiteral("flyViewCameraStrip_ev"), QStringLiteral("flyViewCameraStrip_aperture")};
                        const auto shown = [this, &names] {
                            QStringList texts;
                            for (const QString& name : names) {
                                const QQuickItem* const item = findItem(_rootItem, name);
                                texts.append(item && item->isVisible() ? item->property("text").toString() : QString());
                            }
                            return texts;
                        };

                        // Auto exposure: only exposure compensation applies
                        QTRY_COMPARE(shown(), QStringList({QString(), QString(), QStringLiteral("0"), QString()}));

                        camera->exposureMode()->setRawValue(1);
                        QTRY_COMPARE(shown(), QStringList({QStringLiteral("1/500"), QStringLiteral("200"), QString(), QStringLiteral("f/2.8")}));

                        // In a window too narrow for the strip, the tool strip stays on top and keeps its clicks
                        const QQuickItem* const strip = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        const QQuickItem* const toolStrip = findVisibleItem(_rootItem, QStringLiteral("flyViewToolStrip"));
                        QVERIFY(strip && toolStrip);
                        const auto sceneRect = [](const QQuickItem* item) { return item->mapRectToScene(item->boundingRect()); };
                        _window->resize(_window->width() - qRound(sceneRect(strip).left() - sceneRect(toolStrip).left()), _window->height());
                        QTRY_COMPARE_LT(sceneRect(strip).left(), sceneRect(toolStrip).center().x());
                        const QPointF overlap = sceneRect(strip).intersected(sceneRect(toolStrip)).center();
                        QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, overlap.toPoint());
                        QVERIFY2(!dialogVisible(QStringLiteral("Settings")), "The camera strip took a click on the tool strip");
                    });
}
