#include "FlyViewCameraCaptureUITest.h"

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "MAVLinkLib.h"
#include "MavlinkCameraControlInterface.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "QGCCameraManager.h"
#include "SettingsManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(FlyViewCameraCaptureUITest)

namespace {

const QString kCameraPageName = QStringLiteral("cameraPanel_cameraPage");

}  // namespace

MavlinkCameraControlInterface* FlyViewCameraCaptureUITest::_firstCamera(Vehicle* vehicle)
{
    const auto currentCamera = [vehicle] {
        QGCCameraManager* const cameraManager = vehicle->cameraManager();
        return cameraManager ? qobject_cast<MavlinkCameraControlInterface*>(cameraManager->currentCameraInstance()) : nullptr;
    };
    const bool found = QTest::qWaitFor([&currentCamera] { return currentCamera() && (currentCamera()->compID() == MAV_COMP_ID_CAMERA); }, TestTimeout::longMs());
    return found ? currentCamera() : nullptr;
}

void FlyViewCameraCaptureUITest::_testTimelapseShutterStopsCapture()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        MavlinkCameraControlInterface* const camera = _firstCamera(vehicle);
                        QVERIFY(camera);
                        QVERIFY(camera->canTakePhoto());
                        QVERIFY_TRUE_WAIT(camera->capturePhotosState() == MavlinkCameraControlInterface::CapturePhotosStateIdle, TestTimeout::longMs());

                        // Mock camera 1 starts in video mode; the shutter button is only shown in photo mode
                        // The mode button takes a click beside its icon as well.
                        QVERIFY(clickItemFraction(QStringLiteral("photoVideoControl_photoModeButton"), 0.5, 0.1));
                        QVERIFY_TRUE_WAIT(camera->cameraMode() == MavlinkCameraControlInterface::CAM_MODE_PHOTO, TestTimeout::mediumMs());

                        const QString intervalName = QStringLiteral("cameraSetting_slider_photoLapse");
                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_settingsIcon")));
                        QVERIFY(findVisibleItem(_rootItem, kCameraPageName));
                        QVERIFY(!findVisibleItem(_rootItem, intervalName, 0));
                        QVERIFY(clickButton(QStringLiteral("cameraPanel_timeLapseSwitch")));
                        QTRY_COMPARE(camera->photoCaptureMode(), MavlinkCameraControlInterface::PHOTO_CAPTURE_TIMELAPSE);
                        QVERIFY(findVisibleItem(_rootItem, intervalName));
                        QVERIFY(QMetaObject::invokeMethod(_window, "closeIndicatorDrawer"));
                        QTRY_VERIFY(!findVisibleItem(_rootItem, kCameraPageName, 0));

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

            QVERIFY(!findVisibleItem(_rootItem, kCameraPageName, 0));
            QVERIFY(clickButton(freeName));
            QVERIFY2(findVisibleItem(_rootItem, kCameraPageName), "Clicking the camera strip did not open the camera settings");

            // Where the strip has no room for them, the panel is the only place that has them
            const QString panelFreeName = QStringLiteral("cameraPanel_freeStorage");
            const QString panelBatteryName = QStringLiteral("cameraPanel_battery");
            QVERIFY(findVisibleItem(_rootItem, panelFreeName));
            QVERIFY(findVisibleItem(_rootItem, panelBatteryName));
            QVERIFY(verifyProperty(panelFreeName, "labelText", camera->storageFreeStr(), QStringLiteral("free storage in the panel")));
            QVERIFY(verifyProperty(panelBatteryName, "labelText", camera->batteryRemainingStr(), QStringLiteral("camera battery in the panel")));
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
                        QVERIFY2(findVisibleItem(_rootItem, kCameraPageName), "Clicking the strip's gear did not open the camera settings");
                        QVERIFY2(!findVisibleItem(_rootItem, QStringLiteral("cameraPanel_gimbalTab"), 0), "Gimbal tab shown without a gimbal");

                        // The camera goes with the vehicle, and so must its settings
                        disconnectMockLink(mockLink);
                        QTRY_VERIFY2(!findVisibleItem(_rootItem, kCameraPageName, 0), "The camera settings stayed open after the vehicle was lost");
                    });
}

void FlyViewCameraCaptureUITest::_testCameraPanelOpensAtTabOfWhatWasClicked()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionEnableGimbal); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        const QString gimbalPageName = QStringLiteral("cameraPanel_gimbalPage");
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip_gimbal")));
                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_gimbal")));
                        QVERIFY(findVisibleItem(_rootItem, gimbalPageName));
                        QVERIFY(!findVisibleItem(_rootItem, kCameraPageName, 0));

                        const QString gimbalStatusName = QStringLiteral("cameraPanel_gimbalStatus");
                        QVERIFY(!findVisibleItem(_rootItem, gimbalStatusName, 0));
                        Gimbal* const gimbal = vehicle->gimbalController()->activeGimbal();
                        QVERIFY(gimbal);
                        gimbal->setRetracted(true);
                        QVERIFY(findVisibleItem(_rootItem, gimbalStatusName, 0));
                        gimbal->setRetracted(false);

                        QTest::keyClick(_window, Qt::Key_Escape);
                        QTRY_VERIFY(!findVisibleItem(_rootItem, gimbalPageName, 0));

                        const QQuickItem* const strip = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        QVERIFY(strip);
                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_settingsIcon")));
                        QVERIFY(findVisibleItem(_rootItem, kCameraPageName));

                        // Above the strip and within the window, also with a tab too tall for the room there, which
                        // scrolls
                        const QQuickItem* const panel = findVisibleItem(_rootItem, QStringLiteral("cameraPanel"));
                        const QQuickItem* const drawer = findVisibleItem(_rootItem, QStringLiteral("indicatorDrawerFlickable"));
                        QVERIFY(panel && drawer);
                        const auto aboveStrip = [strip, drawer] {
                            const QRectF rect = sceneRect(drawer);
                            return (rect.top() >= 0) && (rect.bottom() <= strip->mapToScene(QPointF()).y());
                        };
                        QTRY_VERIFY(aboveStrip());
                        QVERIFY(clickButton(QStringLiteral("cameraPanel_gimbalTab")));
                        QVERIFY(findVisibleItem(_rootItem, gimbalPageName));
                        QTRY_COMPARE_GT(panel->height(), drawer->height());
                        QTRY_VERIFY(aboveStrip());

                        // It follows the strip as the window's height changes
                        const int windowHeight = _window->height();
                        for (const int height : {windowHeight - 60, windowHeight}) {
                            const qreal stripTop = strip->mapToScene(QPointF()).y();
                            const qreal drawerBottom = sceneRect(drawer).bottom();
                            _window->resize(_window->width(), height);
                            QTRY_COMPARE_NE(strip->mapToScene(QPointF()).y(), stripTop);
                            QTRY_COMPARE(sceneRect(drawer).bottom() - drawerBottom, strip->mapToScene(QPointF()).y() - stripTop);
                            QVERIFY(aboveStrip());
                        }
                        QVERIFY(clickButton(QStringLiteral("cameraPanel_videoTab")));
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("cameraPanel_videoPage")));
                        QVERIFY(!findVisibleItem(_rootItem, gimbalPageName, 0));
                    });
}

void FlyViewCameraCaptureUITest::_testRefusedGimbalCommandOffersToRequestControl()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableGimbal); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        const QString title = QStringLiteral("Take Gimbal Control");
                        // Offered again after it was declined
                        for (int i = 0; i < 2; i++) {
                            emit vehicle->gimbalController()->showAcquireGimbalControlPopup();
                            QVERIFY(waitForDialog(title));
                            QVERIFY(rejectDialog());
                            QTRY_VERIFY(!dialogVisible(title));
                        }

                        // Goes away with the vehicle it is about
                        emit vehicle->gimbalController()->showAcquireGimbalControlPopup();
                        QVERIFY(waitForDialog(title));
                        MultiVehicleManager::instance()->setActiveVehicle(nullptr);
                        QTRY_VERIFY(!dialogVisible(title));
                        MultiVehicleManager::instance()->setActiveVehicle(vehicle);
                        QTRY_COMPARE(MultiVehicleManager::instance()->activeVehicle(), vehicle);

                        QTRY_VERIFY_WITH_TIMEOUT(vehicle->gimbalController()->activeGimbal(), TestTimeout::longMs());
                        const Gimbal* const gimbal = vehicle->gimbalController()->activeGimbal();
                        QVERIFY(!gimbal->gimbalHaveControl());
                        emit vehicle->gimbalController()->showAcquireGimbalControlPopup();
                        QVERIFY(waitForDialog(title));
                        QVERIFY(acceptDialog());
                        QTRY_VERIFY_WITH_TIMEOUT(gimbal->gimbalHaveControl(), TestTimeout::longMs());
                    });
}

void FlyViewCameraCaptureUITest::_testCameraStripShowsExposureSettingsThatApply()
{
    // The downloaded camera definition is cached there: a fresh folder has it come over MAVLink FTP each time
    SettingsManager::instance()->appSettings()->savePath()->setRawValue(tempDirPath());

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionCameraDefinition); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        MavlinkCameraControlInterface* const camera = _firstCamera(vehicle);
                        QVERIFY(camera);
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

                        const QQuickItem* const strip = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        const QQuickItem* const toolStrip = findVisibleItem(_rootItem, QStringLiteral("flyViewToolStrip"));
                        QVERIFY(strip && toolStrip);
                        const auto narrowUntil = [this](const auto& condition) {
                            while (!condition() && (_window->width() > 50)) {
                                if (!setWindowWidth(_window->width() - 10) || !QQuickTest::qWaitForPolish(_window)) {
                                    return false;
                                }
                            }
                            return condition();
                        };

                        // As the window gets narrower the strip leaves out the exposure settings, then the storage
                        const QString freeName = QStringLiteral("flyViewCameraStrip_free");
                        const QStringList noneShown({QString(), QString(), QString(), QString()});
                        QVERIFY(findVisibleItem(_rootItem, freeName));
                        QVERIFY(narrowUntil([&shown, &noneShown] { return shown() == noneShown; }));
                        QVERIFY(findVisibleItem(_rootItem, freeName, 0));
                        QCOMPARE_GE(sceneRect(strip).left(), sceneRect(toolStrip).left());
                        QVERIFY(narrowUntil([this, &freeName] { return !findVisibleItem(_rootItem, freeName, 0); }));
                        QCOMPARE_GE(sceneRect(strip).left(), sceneRect(toolStrip).left());

                        // Where even the rest has no room beside the tool strip, that stays on top and keeps its clicks
                        QVERIFY(narrowUntil([strip, toolStrip] { return sceneRect(strip).left() < sceneRect(toolStrip).center().x(); }));
                        _window->setMinimumHeight(0);
                        _window->resize(_window->width(), _window->height() - qRound(sceneRect(strip).center().y() - sceneRect(toolStrip).center().y()));
                        const auto overlap = [strip, toolStrip] { return sceneRect(strip).intersected(sceneRect(toolStrip)); };
                        QTRY_VERIFY(!overlap().isEmpty());
                        QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, overlap().center().toPoint());
                        QVERIFY2(!findVisibleItem(_rootItem, kCameraPageName, 0), "The camera strip took a click on the tool strip");
                    });
}

void FlyViewCameraCaptureUITest::_testCameraSettingSliderShowsCurrentValue()
{
    // The downloaded camera definition is cached there: a fresh folder has it come over MAVLink FTP each time
    SettingsManager::instance()->appSettings()->savePath()->setRawValue(tempDirPath());

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionCameraDefinition); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        MavlinkCameraControlInterface* const camera = _firstCamera(vehicle);
                        QVERIFY(camera);
                        QVERIFY_TRUE_WAIT(camera->paramComplete(), TestTimeout::longMs());
                        const QString settingName = QStringLiteral("IMG_CONTRAST");
                        Fact* const contrast = camera->getFact(settingName);
                        QVERIFY(contrast);

                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_settingsIcon")));
                        const QString sliderName = QStringLiteral("cameraSetting_slider_") + settingName;
                        QQuickItem* const slider = findVisibleItem(_rootItem, sliderName);
                        QVERIFY(slider);
                        const auto valueText = [slider] { return slider->property("valueText").toString(); };
                        QTRY_COMPARE(valueText(), QStringLiteral("50"));

                        // One with too many steps to pick a value with a slider is typed in instead
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("cameraSetting_textField_CAL_ID")));
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("cameraSetting_slider_CAL_ID"), 0));
                        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("cameraSetting_textField_") + settingName, 0));

                        // As when the camera reports a new value
                        contrast->containerSetRawValue(30);
                        QTRY_COMPARE(valueText(), QStringLiteral("30"));

                        // Dragged, the slider shows what letting go sets, and only then sets it
                        QVERIFY(waitForItemReady(slider, sliderName));
                        const QPoint target = slider->mapToScene(QPointF(slider->width() * 0.9, slider->height() / 2)).toPoint();
                        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, target);
                        QTRY_COMPARE_GT(valueText().toInt(), 80);
                        QCOMPARE(contrast->rawValue().toInt(), 30);
                        const QString shownWhilePressed = valueText();
                        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, target);
                        QTRY_COMPARE(contrast->rawValue().toString(), shownWhilePressed);
                        QCOMPARE(valueText(), shownWhilePressed);

                        // Sorted by its whole name, or else by its prefix
                        const std::pair<QString, QString> sections[] = {
                            {QStringLiteral("image"), QStringLiteral("cameraSetting_comboBox_CAM_EXPMODE")},
                            {QStringLiteral("image"), sliderName},
                            {QStringLiteral("calibration"), QStringLiteral("cameraSetting_textField_CAL_ID")},
                        };
                        for (const auto& [section, controlName] : sections) {
                            QQuickItem* const sectionItem = findVisibleItem(_rootItem, QStringLiteral("cameraPanel_section_") + section);
                            QVERIFY2(sectionItem && findVisibleItem(sectionItem, controlName), qPrintable(controlName));
                        }

                        // The other camera has no definition: the panel stays open without the sections
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QTRY_COMPARE_GT_WITH_TIMEOUT(cameraManager->cameras()->count(), 1, TestTimeout::longMs());
                        cameraManager->setCurrentCamera(1);
                        for (const auto& [section, controlName] : sections) {
                            QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("cameraPanel_section_") + section, 0));
                        }
                        QVERIFY(findVisibleItem(_rootItem, kCameraPageName, 0));
                    });
}

void FlyViewCameraCaptureUITest::_testCameraCommandsAskFirst()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        MavlinkCameraControlInterface* const camera = _firstCamera(vehicle);
                        QVERIFY(camera);
                        QVERIFY_TRUE_WAIT(camera->storageStatus() == MavlinkCameraControlInterface::STORAGE_READY, TestTimeout::longMs());
                        QTRY_COMPARE_GT_WITH_TIMEOUT(cameraManager->cameras()->count(), 1, TestTimeout::longMs());
                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_settingsIcon")));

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
                            const auto sentCount = [&mockLink, command](int compId) { return mockLink->receivedMavCommandCount(command, compId); };
                            const auto ask = [this, &buttonName, &dialogTitle] {
                                return clickButtonScrolled(buttonName, QStringLiteral("indicatorDrawerFlickable")) && waitForDialog(dialogTitle);
                            };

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
                    });
}

void FlyViewCameraCaptureUITest::_testHoldHeadingSwitchFollowsGimbal()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableGimbal); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        GimbalController* const gimbalController = vehicle->gimbalController();
                        QTRY_VERIFY_WITH_TIMEOUT(gimbalController->activeGimbal(), TestTimeout::longMs());
                        const Gimbal* const gimbal = gimbalController->activeGimbal();
                        gimbalController->acquireGimbalControl();
                        QTRY_VERIFY_WITH_TIMEOUT(gimbal->gimbalHaveControl(), TestTimeout::longMs());

                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_gimbal")));
                        const QString switchName = QStringLiteral("cameraPanel_holdHeadingSwitch");
                        const QQuickItem* const holdHeading = findVisibleItem(_rootItem, switchName);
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
                    });
}
