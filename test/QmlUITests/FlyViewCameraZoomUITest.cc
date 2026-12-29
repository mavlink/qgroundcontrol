#include "FlyViewCameraZoomUITest.h"

#include <QtCore/QScopeGuard>
#include <QtGui/QColor>
#include <QtGui/QPointingDevice>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "CameraTestHelpers.h"
#include "Fact.h"
#include "FirmwarePluginManager.h"
#include "Gimbal.h"
#include "GimbalController.h"
#include "GimbalControllerSettings.h"
#include "MavlinkCameraControlInterface.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MockLinkGimbal.h"
#include "QGCCameraManager.h"
#include "QGCMAVLink.h"
#include "QGCVideoStreamInfo.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VideoManager.h"
#include "VideoSettings.h"
#include "VideoStreamController.h"

UT_REGISTER_TEST(FlyViewCameraZoomUITest)

namespace {

const QString kToolStripTab = QStringLiteral("flyViewToolStripToggle");
const QString kCameraControlsTab = QStringLiteral("flyViewCameraControlsToggle");

}  // namespace

void FlyViewCameraZoomUITest::_selectZoomCamera(Vehicle* vehicle, MavlinkCameraControlInterface*& camera)
{
    camera = CameraTest::selectCamera(vehicle);
    QVERIFY(camera);
    QVERIFY(camera->hasZoom());
    QVERIFY_TRUE_WAIT(qFuzzyCompare(camera->zoomLevel(), 1.0), TestTimeout::longMs());
}

void FlyViewCameraZoomUITest::_clickCameraControlsTab()
{
    QVERIFY(clickButton(kCameraControlsTab));
    // Takes a second click for that of a double-click
    QTRY_VERIFY(!findItem(_rootItem, QStringLiteral("flyViewDoubleClickGuard"))->isVisible());
    QVERIFY(QQuickTest::qWaitForPolish(_window));
}

void FlyViewCameraZoomUITest::_testCameraControlsTabHidesControlsAndStrip()
{
    // The second start of the user interface finds the controls as the first one left them
    for (const bool savedShown : {true, false}) {
        runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                        [this, savedShown](QPointer<MockLink>, Vehicle* vehicle) {
                            MavlinkCameraControlInterface* camera = nullptr;
                            QVERIFY_NO_FAILURE(_selectZoomCamera(vehicle, camera));
                            const QQuickItem* const tab = findVisibleItem(_rootItem, kCameraControlsTab);
                            QVERIFY(tab);
                            const auto verifyShown = [&](bool shown, bool fullScreen) {
                                for (const QString& name : {QStringLiteral("flyViewCameraStrip"), QStringLiteral("photoVideoControl_photoModeButton")}) {
                                    QTRY_VERIFY2(!!findVisibleItem(_rootItem, name, 0) == shown, qPrintable(name));
                                }
                                // Only these
                                QCOMPARE(!!findVisibleItem(_rootItem, QStringLiteral("flyViewToolStrip"), 0), !fullScreen);
                                QVERIFY(tab->isVisible());
                                if (shown) {
                                    QTRY_COMPARE(sceneRect(tab).right(), sceneRect(findItem(_rootItem, QStringLiteral("flyViewCameraControls"))).left());
                                } else {
                                    QTRY_COMPARE(sceneRect(tab).right(), qreal(_window->width()));
                                }
                            };

                            QVERIFY_NO_FAILURE(verifyShown(savedShown, false));
                            QVERIFY_NO_FAILURE(_clickCameraControlsTab());
                            QVERIFY_NO_FAILURE(verifyShown(!savedShown, false));

                            // Full screen starts without them each time, and leaves them as they were
                            for (int i = 0; i < 2; i++) {
                                VideoManager::instance()->setFullScreen(true);
                                QVERIFY_NO_FAILURE(verifyShown(false, true));
                                QVERIFY_NO_FAILURE(_clickCameraControlsTab());
                                QVERIFY_NO_FAILURE(verifyShown(true, true));
                                VideoManager::instance()->setFullScreen(false);
                                QVERIFY_NO_FAILURE(verifyShown(!savedShown, false));
                            }
                        });
        if (QTest::currentTestFailed()) {
            return;
        }
    }
}

void FlyViewCameraZoomUITest::_testCompassStripShownOverVideoClearOfWidgets()
{
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    videoSettings->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this, videoSettings](QPointer<MockLink>, Vehicle*) {
                        const QQuickItem* const compass = findItem(_rootItem, QStringLiteral("flyViewCompassStrip"));
                        const QQuickItem* const cameraStrip = findItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        const QQuickItem* const toolStripTab = findItem(_rootItem, kToolStripTab);
                        const QQuickItem* const widgetLayer = findItem(_rootItem, QStringLiteral("flyViewWidgetLayer"));
                        QVERIFY(compass && cameraStrip && toolStripTab && widgetLayer);
                        QVERIFY2(!compass->isVisible(), "Compass strip over the map");

                        const auto clearOfCameraStrip = [&] { return !sceneRect(compass).intersects(sceneRect(cameraStrip)) && (sceneRect(compass).left() > 0); };
                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        QTRY_VERIFY(compass->isVisible());
                        QTRY_VERIFY(clearOfCameraStrip());
                        QTRY_COMPARE_GT(sceneRect(compass).left(), sceneRect(toolStripTab).right());
                        // Below the toolbar
                        QTRY_COMPARE_GE(sceneRect(compass).top(), sceneRect(widgetLayer).top());

                        VideoManager::instance()->setFullScreen(true);
                        QTRY_COMPARE_LT(sceneRect(compass).top(), sceneRect(widgetLayer).top());
                        QVERIFY_NO_FAILURE(_clickCameraControlsTab());
                        QVERIFY(cameraStrip->isVisible());
                        QTRY_VERIFY(clearOfCameraStrip());

                        // Below the bar over a picture wider than the window, which a cropped picture doesn't have
                        const qreal margin = sceneRect(compass).top();
                        videoSettings->forcedAspectRatio()->setRawValue(VideoSettings::AspectRatio16x9);
                        const qreal bar = (_window->height() - (_window->width() * 9.0 / 16.0)) / 2;
                        QCOMPARE_GT(bar, 0.0);
                        QTRY_COMPARE(sceneRect(compass).top(), bar + margin);
                        QVERIFY(clearOfCameraStrip());
                        videoSettings->videoFit()->setRawValue(VideoSettings::VideoFitFillWindow);
                        QTRY_COMPARE(sceneRect(compass).top(), margin);

                        videoSettings->showCompassStrip()->setRawValue(false);
                        QVERIFY(!compass->isVisible());
                        videoSettings->showCompassStrip()->setRawValue(true);
                        QVERIFY(compass->isVisible());
                        VideoManager::instance()->setFullScreen(false);

                        // In a narrower window it goes below the camera strip, and away where it has no room there either
                        bool wasBelow = false;
                        const auto clearOfWidgets = [&] { return clearOfCameraStrip() && (sceneRect(compass).left() > sceneRect(toolStripTab).right()); };
                        while (compass->isVisible() && (_window->width() > 200)) {
                            QTRY_VERIFY2(!compass->isVisible() || clearOfWidgets(), qPrintable(QString::number(_window->width())));
                            wasBelow |= sceneRect(compass).top() >= sceneRect(cameraStrip).bottom();
                            QVERIFY(setWindowWidth(_window->width() - 40));
                            QVERIFY(QQuickTest::qWaitForPolish(_window));
                        }
                        QVERIFY(wasBelow);
                        QVERIFY(!compass->isVisible());
                    });
}

void FlyViewCameraZoomUITest::_testZoomLevelShownOverFullSizeVideoOnly()
{
    // A configured video stream is what makes the Fly View offer the video
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        MavlinkCameraControlInterface* camera = nullptr;
                        QVERIFY_NO_FAILURE(_selectZoomCamera(vehicle, camera));

                        const QString zoomName = QStringLiteral("flyViewCameraStrip_zoom");
                        const QString levelName = QStringLiteral("cameraZoomLevelLabel");
                        const QQuickItem* const zoomItem = findItem(_rootItem, zoomName);
                        QVERIFY(zoomItem);
                        QVERIFY2(!zoomItem->isVisible(), "Zoom level shown while the map has the full view");

                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        QVERIFY2(findVisibleItem(_rootItem, zoomName), "Zoom level never shown with the full-size video");
                        VideoManager::instance()->setFullScreen(true);
                        QVERIFY_NO_FAILURE(_clickCameraControlsTab());
                        QVERIFY2(findVisibleItem(_rootItem, zoomName), "Zoom level hidden in full screen");
                        VideoManager::instance()->setFullScreen(false);
                        QVERIFY(verifyProperty(levelName, "text", QStringLiteral("1%"), QStringLiteral("initial zoom")));

                        // A zoom QGC did not choose, as from a joystick, shows once CAMERA_SETTINGS reports it
                        camera->stepZoom(1);
                        QVERIFY_TRUE_WAIT(camera->zoomLevel() > 1.0, TestTimeout::mediumMs());
                        QVERIFY(verifyProperty(levelName, "text", QStringLiteral("%1%").arg(qRound(camera->zoomLevel())), QStringLiteral("stepped zoom")));

                        // Without a video source the map takes the full view, and the zoom goes with the video
                        Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
                        videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoDisabled));
                        QTRY_VERIFY(!VideoManager::instance()->hasVideo());
                        QTRY_VERIFY2(!zoomItem->isVisible(), "Zoom level left over the map after the video went away");
                        videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
                        QTRY_VERIFY(zoomItem->isVisible());

                        QVERIFY_NO_FAILURE(flyView().showMap());
                        QTRY_VERIFY(!zoomItem->isVisible());
                    });
}

void FlyViewCameraZoomUITest::_testPinchAndWheelOnFullSizeVideoStepZoom()
{
    // A configured video stream is what makes the Fly View offer the video
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
    Fact* const virtualJoystick = SettingsManager::instance()->appSettings()->virtualJoystick();
    virtualJoystick->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        MavlinkCameraControlInterface* camera = nullptr;
                        QVERIFY_NO_FAILURE(_selectZoomCamera(vehicle, camera));

                        // The video's mouse area handles presses only while the video has the full view
                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        QQuickItem* const mouseArea = findItem(_rootItem, QStringLiteral("videoViewMouseArea"));

                        QObject* const clickTimer = mouseArea->findChild<QObject*>(QStringLiteral("videoViewClickTimer"));
                        QVERIFY(clickTimer);

                        QPointingDevice* const touchScreen = QTest::createTouchDevice();
                        // A real window merges touch moves until the next frame's sync; render two
                        // frames per move so a sync is sure to follow the commit
                        const auto commitTouchMove = [this](QTest::QTouchEventSequence& touch) {
                            touch.commit();
                            for (int frame = 0; frame < 2; frame++) {
                                QSignalSpy frameSpy(_window, &QQuickWindow::frameSwapped);
                                _window->update();
                                QVERIFY_SIGNAL_WAIT(frameSpy, TestTimeout::shortMs());
                            }
                        };
                        const QPoint center(_window->width() / 2, _window->height() / 2);
                        auto zoomCommandCount = [&mockLink] { return mockLink->receivedMavCommandCount(MAV_CMD_SET_CAMERA_ZOOM, MAV_COMP_ID_CAMERA); };
                        const int baseline = zoomCommandCount();

                        // The first finger down is a press of the mouse area's. The second one makes the two a pinch: the first
                        // finger's movement is no drag, and lifting it no click
                        {
                            QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                            touch.press(0, center + QPoint(-50, 0)).commit();
                            QTRY_VERIFY(mouseArea->property("pressed").toBool());
                            touch.stationary(0).press(1, center + QPoint(50, 0)).commit();
                            QTRY_VERIFY(mouseArea->property("_pinched").toBool());
                            for (int i = 1; i <= 10; i++) {
                                QVERIFY_NO_FAILURE(commitTouchMove(touch.move(0, center + QPoint(-50 - (i * 10), 0)).move(1, center + QPoint(50 + (i * 10), 0))));
                                QVERIFY(!mouseArea->property("_dragging").toBool());
                            }
                            touch.release(0, center + QPoint(-150, 0)).release(1, center + QPoint(150, 0)).commit();
                        }
                        QTRY_VERIFY(!mouseArea->property("pressed").toBool());
                        QVERIFY(!clickTimer->property("running").toBool());
                        QVERIFY_TRUE_WAIT(zoomCommandCount() > baseline, TestTimeout::mediumMs());
                        QVERIFY_TRUE_WAIT(camera->zoomLevel() > 1.0, TestTimeout::mediumMs());

                        // One finger is still the mouse area's: its movement is a drag
                        {
                            QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                            touch.press(0, center).commit();
                            QVERIFY_NO_FAILURE(commitTouchMove(touch.move(0, center + QPoint(40, 0))));
                            QTRY_VERIFY(mouseArea->property("_dragging").toBool());
                            touch.release(0, center + QPoint(40, 0)).commit();
                        }
                        QTRY_VERIFY(!mouseArea->property("_dragging").toBool());
                        QVERIFY(!clickTimer->property("running").toBool());

                        // ... and its tap a click
                        {
                            QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                            touch.press(0, center + QPoint(0, 60)).commit();
                            touch.release(0, center + QPoint(0, 60)).commit();
                        }
                        QTRY_VERIFY(clickTimer->property("running").toBool());

                        // A touch that another item has is none of the pinch's. With a thumb on each virtual joystick, a finger on
                        // the video is the mouse area's press, and each joystick still gets the release of its thumb
                        const QList<QQuickItem*> pads = flyView().joystickPads();
                        QCOMPARE(pads.size(), 2);
                        const auto padCenter = [](const QQuickItem* pad) { return pad->mapToScene(QPointF(pad->width() / 2, pad->height() / 2)).toPoint(); };
                        const QPoint thumbs[] = {padCenter(pads.at(0)), padCenter(pads.at(1))};
                        const QPoint finger = center + QPoint(0, -80);
                        {
                            QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                            touch.press(0, thumbs[0]).commit();
                            QTRY_VERIFY(pads.at(0)->property("touchActive").toBool());
                            touch.stationary(0).press(1, thumbs[1]).commit();
                            QTRY_VERIFY(pads.at(1)->property("touchActive").toBool());
                            touch.stationary(0).stationary(1).press(2, finger).commit();
                            QTRY_VERIFY(mouseArea->property("pressed").toBool());
                            QVERIFY(!mouseArea->property("_pinched").toBool());
                            touch.release(0, thumbs[0]).stationary(1).stationary(2).commit();
                            QTRY_VERIFY(!pads.at(0)->property("touchActive").toBool());
                            touch.release(1, thumbs[1]).stationary(2).commit();
                            QTRY_VERIFY(!pads.at(1)->property("touchActive").toBool());
                            touch.release(2, finger).commit();
                        }
                        QTRY_VERIFY(!mouseArea->property("pressed").toBool());

                        // The mouse wheel reaches the zoom through the mouse area
                        QTRY_VERIFY(!vehicle->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_SET_CAMERA_ZOOM));
                        const int beforeWheel = zoomCommandCount();
                        QTest::wheelEvent(_window, center, QPoint(0, 120));
                        QVERIFY_TRUE_WAIT(zoomCommandCount() == beforeWheel + 1, TestTimeout::mediumMs());
                    });
}

void FlyViewCameraZoomUITest::_testHoldAndDragOnVideoMoveGimbal()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    const auto startMockLink = [] {
        auto* const config = new MockConfiguration(QStringLiteral("Gimbal Camera MockLink"));
        config->setFirmwareType(MAV_AUTOPILOT_PX4);
        config->setVehicleType(MAV_TYPE_QUADROTOR);
        config->setEnableCamera(true);
        config->setCameraThermalStream(MockConfiguration::CameraThermalStreamSecondStream);
        config->setEnableGimbal(true);
        return MockLink::startMockLink(config);
    };
    runWithMockLink(startMockLink, [this](QPointer<MockLink> mockLink, Vehicle* vehicle) {
        MavlinkCameraControlInterface* camera = nullptr;
        QVERIFY_NO_FAILURE(_selectZoomCamera(vehicle, camera));
        QTRY_VERIFY(vehicle->gimbalController()->activeGimbal());
        QVERIFY_NO_FAILURE(flyView().showVideo());
        QObject* const holdTimer = findItem(_rootItem, QStringLiteral("videoViewMouseArea"))->findChild<QObject*>(QStringLiteral("videoViewHoldTimer"));
        QVERIFY(holdTimer);

        mavlink_camera_fov_status_t fov{};
        fov.hfov = 40.0f;
        fov.vfov = 20.0f;
        camera->handleCameraFovStatus(fov);
        const auto commands = [mockLink] { return mockLink->receivedMavCommandCount(MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW); };
        const int before = commands();
        // The mock gimbal sways until it is told where to point
        MockLinkGimbal* const gimbal = mockLink->mockLinkGimbal();
        QVERIFY(gimbal);
        const float yawBefore = 5.0f;
        gimbal->setAttitudeDeg(0.0f, 0.0f, yawBefore);
        const Fact* const bodyYaw = vehicle->gimbalController()->activeGimbal()->bodyYaw();
        QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(bodyYaw->rawValue().toFloat() - yawBefore), 0.1f, TestTimeout::mediumMs());

        // Halfway from the centre to the right edge
        const QPoint spot(_window->width() * 3 / 4, _window->height() / 2);
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QVERIFY(holdTimer->property("running").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(commands(), before + 1, TestTimeout::mediumMs());
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, spot);

        mavlink_message_t message{};
        QVERIFY(mockLink->lastReceivedMavCommand(MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW, message));
        mavlink_command_long_t command{};
        mavlink_msg_command_long_decode(&message, &command);
        QCOMPARE_LT(qAbs(command.param2 - yawBefore - 10.3f), 0.5f);

        // The thermal picture in place of the video covers an angle of its own
        QTRY_COMPARE(camera->selectableStreams().size(), 2);
        // The application, not the test, has the video manager follow the vehicle
        VideoStreamController* const primaryStream = VideoManager::instance()->primaryStream();
        const auto restoreStream = qScopeGuard([primaryStream] { primaryStream->setStreamInfo(nullptr); });
        const auto showThermal = [camera, primaryStream](bool thermal) {
            camera->setCurrentStream(thermal ? 1 : 0);
            primaryStream->setStreamInfo(thermal ? camera->currentStreamInstance() : nullptr);
        };
        const QString trackingButtonName = QStringLiteral("flyViewCameraStrip_trackingButton");
        QVERIFY(findVisibleItem(_rootItem, trackingButtonName));
        showThermal(true);
        QVERIFY(primaryStream->streamInfo()->isThermal());
        QVERIFY2(!findVisibleItem(_rootItem, trackingButtonName, 0), "Tracking offered on the thermal picture");
        fov.hfov = 10.0f;
        fov.vfov = 5.0f;
        fov.stream_id = primaryStream->streamInfo()->streamID();
        camera->handleCameraFovStatus(fov);
        const float yawBeforeThermal = command.param2;
        QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(bodyYaw->rawValue().toFloat() - yawBeforeThermal), 0.1f, TestTimeout::mediumMs());
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QTRY_COMPARE_WITH_TIMEOUT(commands(), before + 2, TestTimeout::mediumMs());
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QVERIFY(mockLink->lastReceivedMavCommand(MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW, message));
        mavlink_msg_command_long_decode(&message, &command);
        QCOMPARE_LT(qAbs(command.param2 - yawBeforeThermal - 2.5f), 0.5f);

        // A drag moves the gimbal at a steady rate, and its end stops it
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QTest::mouseMove(_window, spot - QPoint(_window->width() / 4, 0));
        QTRY_COMPARE_GT(gimbal->lastSetAttitudeCommand().count, 1);
        const float maxSpeed = SettingsManager::instance()->gimbalControllerSettings()->cameraSlideSpeed()->rawValue().toFloat();
        QCOMPARE_LT(qAbs(gimbal->lastSetAttitudeCommand().yawRateDegS + (maxSpeed / 2.0f)), 0.5f);
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, spot - QPoint(_window->width() / 4, 0));
        QTRY_COMPARE(gimbal->lastSetAttitudeCommand().yawRateDegS, 0.0f);

        // While the user is to choose the camera's target, a press is for that
        showThermal(false);
        camera->toggleTracking();
        QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_CHOOSING);
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QVERIFY(!holdTimer->property("running").toBool());
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QTRY_COMPARE_WITH_TIMEOUT(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_ACTIVE, TestTimeout::mediumMs());
        QTRY_VERIFY_WITH_TIMEOUT(camera->trackingImageIsActive(), TestTimeout::mediumMs());
        QCOMPARE(commands(), before + 2);

        // What is tracked is not marked on the thermal picture, where it is elsewhere, but the tracking can be ended
        const QQuickItem* const marker = findItem(_rootItem, QStringLiteral("cameraTrackingStatus"));
        QVERIFY(marker);
        QVERIFY(marker->isVisible());
        showThermal(true);
        QVERIFY(!marker->isVisible());
        QVERIFY(findVisibleItem(_rootItem, trackingButtonName));
        showThermal(false);
        QVERIFY(marker->isVisible());
        QCOMPARE(gimbal->lastSetAttitudeCommand().yawRateDegS, 0.0f);

        // With the target chosen a drag moves the gimbal again, which ends the tracking
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QTest::mouseMove(_window, spot - QPoint(_window->width() / 4, 0));
        QTRY_COMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
        QTRY_COMPARE_LT(gimbal->lastSetAttitudeCommand().yawRateDegS, 0.0f);
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, spot - QPoint(_window->width() / 4, 0));
        QTRY_COMPARE(mockLink->receivedMavCommandCount(MAV_CMD_CAMERA_STOP_TRACKING), 1);
        QTRY_COMPARE(gimbal->lastSetAttitudeCommand().yawRateDegS, 0.0f);

        // A drag ends as another gimbal becomes the active one: it stops the former and leaves the new one alone
        GimbalController* const gimbalController = vehicle->gimbalController();
        Gimbal* const formerGimbal = gimbalController->activeGimbal();
        Gimbal otherGimbal(*formerGimbal);
        otherGimbal.deviceId()->setRawValue(MAV_COMP_ID_GIMBAL2);
        const auto restoreGimbal = qScopeGuard([gimbalController, formerGimbal] { gimbalController->setActiveGimbal(formerGimbal); });
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, spot);
        QTest::mouseMove(_window, spot - QPoint(_window->width() / 4, 0));
        QTRY_COMPARE_LT(gimbal->lastSetAttitudeCommand().yawRateDegS, 0.0f);
        gimbalController->setActiveGimbal(&otherGimbal);
        QTRY_COMPARE(gimbal->lastSetAttitudeCommand().yawRateDegS, 0.0f);
        // Several of the drag's 100 ms repeats
        QVERIFY(!QTest::qWaitFor([gimbal] { return gimbal->lastSetAttitudeCommand().deviceId == MAV_COMP_ID_GIMBAL2; }, 400));
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, spot - QPoint(_window->width() / 4, 0));
    });
}

void FlyViewCameraZoomUITest::_testToolStripTabHidesEverything()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QTRY_COMPARE_GE(cameraManager->cameras()->count(), 2);
                        const QQuickItem* const tab = findVisibleItem(_rootItem, kToolStripTab);
                        const QQuickItem* const toolStrip = findVisibleItem(_rootItem, QStringLiteral("flyViewToolStrip"));
                        const QQuickItem* const guard = findItem(_rootItem, QStringLiteral("flyViewDoubleClickGuard"));
                        QVERIFY(tab && toolStrip && guard);
                        const QStringList elementNames{
                            QStringLiteral("toolbar_gpsIndicator"), QStringLiteral("flyViewWidgetLayer"), QStringLiteral("flyViewToolStrip"),
                            QStringLiteral("flyViewTiles"),         QStringLiteral("flyViewCameraStrip"), QStringLiteral("photoVideoControl_photoModeButton")};

                        for (const bool overVideo : {false, true}) {
                            if (overVideo) {
                                QVERIFY_NO_FAILURE(flyView().showVideo());
                            }
                            QTRY_COMPARE(sceneRect(tab).left(), sceneRect(toolStrip).right());
                            const QRectF rect = sceneRect(tab);
                            for (const bool fullScreen : {true, false}) {
                                // The tab moves from under the second click, which is then not one on the video
                                QTest::mouseDClick(_window, Qt::LeftButton, Qt::NoModifier, sceneRect(tab).center().toPoint());
                                QCOMPARE(VideoManager::instance()->fullScreen(), fullScreen);
                                QTRY_VERIFY(!guard->isVisible());
                                QVERIFY(QQuickTest::qWaitForPolish(_window));
                                for (const QString& name : elementNames) {
                                    QTRY_VERIFY2(!findVisibleItem(_rootItem, name, 0) == fullScreen, qPrintable(name));
                                }
                                QVERIFY(tab->isVisible());
                                QTRY_COMPARE(sceneRect(tab).topLeft(), fullScreen ? QPointF(0, rect.top()) : rect.topLeft());
                            }
                        }

                        // A double-click on the camera controls is not one on the video, which would leave full screen
                        VideoManager::instance()->setFullScreen(true);
                        QVERIFY_NO_FAILURE(_clickCameraControlsTab());
                        const QQuickItem* const cameraControl = findVisibleItem(_rootItem, QStringLiteral("photoVideoControl_photoModeButton"));
                        QVERIFY(cameraControl);
                        QTest::mouseDClick(_window, Qt::LeftButton, Qt::NoModifier, sceneRect(cameraControl).center().toPoint());
                        QVERIFY(VideoManager::instance()->fullScreen());
                        QTRY_COMPARE_WITH_TIMEOUT(cameraManager->currentCameraInstance()->cameraMode(), MavlinkCameraControlInterface::CAM_MODE_PHOTO, TestTimeout::mediumMs());

                        // Losing the video for the map brings everything back
                        SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoDisabled));
                        QTRY_VERIFY(!VideoManager::instance()->fullScreen());
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("flyViewWidgetLayer")));
                    });
}

void FlyViewCameraZoomUITest::_testCameraStripAndTilesHaveTheirCorners()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        const QQuickItem* const strip = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        const QQuickItem* const tiles = findVisibleItem(_rootItem, QStringLiteral("flyViewTiles"));
                        const QQuickItem* const widgetLayer = findVisibleItem(_rootItem, QStringLiteral("flyViewWidgetLayer"));
                        const QQuickItem* const valuesBar = findVisibleItem(_rootItem, QStringLiteral("flyViewValuesBar"));
                        const QQuickItem* const instrumentPanel = findVisibleItem(_rootItem, QStringLiteral("flyViewInstrumentPanel"));
                        QVERIFY(strip && tiles && widgetLayer && valuesBar && instrumentPanel);
                        QTRY_COMPARE(sceneRect(strip).topRight(), sceneRect(widgetLayer).topRight());
                        QTRY_COMPARE(sceneRect(tiles).bottomLeft(), sceneRect(widgetLayer).bottomLeft());
                        QTRY_COMPARE_LT(sceneRect(tiles).right(), qMin(sceneRect(valuesBar).left(), sceneRect(instrumentPanel).left()));
                        const QQuickItem* const toolStrip = findVisibleItem(_rootItem, QStringLiteral("flyViewToolStrip"));
                        QVERIFY(toolStrip);
                        QTRY_COMPARE_LT(sceneRect(toolStrip).bottom(), sceneRect(tiles).top());

                        // Full screen hides the toolbar, whose place the strip takes
                        VideoManager::instance()->setFullScreen(true);
                        QVERIFY_NO_FAILURE(_clickCameraControlsTab());
                        const QQuickItem* const cameraControls = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraControls"));
                        QVERIFY(cameraControls);
                        QTRY_COMPARE_LT(sceneRect(strip).bottom(), sceneRect(cameraControls).top());
                        const QRectF windowRect(QPointF(0, 0), _window->size());
                        QTRY_COMPARE_LT(sceneRect(strip).top(), sceneRect(widgetLayer).top());
                        QTRY_COMPARE(windowRect.right() - sceneRect(strip).right(), sceneRect(strip).top());
                        QVERIFY(!tiles->isVisible());
                        VideoManager::instance()->setFullScreen(false);
                    });
}

void FlyViewCameraZoomUITest::_testMultiVehiclePanelLeavesVideoInCameraStrip()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
    SettingsManager::instance()->appSettings()->enableMultiVehiclePanel()->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        MavlinkCameraControlInterface* camera = nullptr;
                        QVERIFY_NO_FAILURE(_selectZoomCamera(vehicle, camera));
                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        QVERIFY(connectAdditionalVehicle([] { return MockLink::startPX4MockLink(); }).first);
                        QVERIFY2(acceptDialog(), "The notice of the second vehicle never shown");

                        // The panel has the camera's controls, and the strip stays in the corner above it, with only the video
                        const QQuickItem* const strip = findItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        QVERIFY(strip);
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip_video")));
                        for (const QString& name : {QStringLiteral("flyViewCameraStrip_zoom"), QStringLiteral("flyViewCameraStrip_trackingButton"),
                                                    QStringLiteral("flyViewCameraStrip_settingsIcon"), kCameraControlsTab}) {
                            QVERIFY2(!findVisibleItem(_rootItem, name, 0), qPrintable(name));
                        }
                        const QQuickItem* const panel = findVisibleItem(_rootItem, QStringLiteral("flyViewTopRightPanel"));
                        QVERIFY(panel);
                        QTRY_COMPARE_LT(sceneRect(strip).bottom(), sceneRect(panel).top());
                        const QQuickItem* const compass = findVisibleItem(_rootItem, QStringLiteral("flyViewCompassStrip"));
                        QVERIFY(compass);
                        QTRY_COMPARE_LT(sceneRect(compass).right(), sceneRect(panel).left());

                        QVERIFY(clickButton(kToolStripTab));
                        QTRY_VERIFY(!panel->isVisible() && !strip->isVisible());
                        QVERIFY2(!findVisibleItem(_rootItem, kCameraControlsTab, 0), "A tab without camera controls");
                        VideoManager::instance()->setFullScreen(false);
                        QTRY_VERIFY(panel->isVisible() && strip->isVisible());
                    });
}

void FlyViewCameraZoomUITest::_testTrackingButtonTogglesTrackingAlsoInFullScreen()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    runWithMockLink(
        [] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera); },
        [this](QPointer<MockLink>, Vehicle* vehicle) {
            MavlinkCameraControlInterface* camera = nullptr;
            QVERIFY_NO_FAILURE(_selectZoomCamera(vehicle, camera));
            QVERIFY(camera->hasTracking());

            // Over the map there is no video to choose a target on, but tracking can be ended
            const QString buttonName = QStringLiteral("flyViewCameraStrip_trackingButton");
            QVERIFY(findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip")));
            QVERIFY2(!findVisibleItem(_rootItem, buttonName, 0), "Tracking button shown over the map");
            camera->startTrackingPoint(QPointF(0.5, 0.5), 0.05);
            QVERIFY2(findVisibleItem(_rootItem, buttonName), "No button to end the tracking");
            QVERIFY(clickButton(buttonName));
            QTRY_COMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
            QVERIFY(!findVisibleItem(_rootItem, buttonName, 0));
            QTRY_VERIFY(!vehicle->isMavCommandPending(camera->compID(), MAV_CMD_CAMERA_TRACK_POINT));

            QVERIFY_NO_FAILURE(flyView().showVideo());
            QVERIFY2(findVisibleItem(_rootItem, buttonName), "Tracking button not in the camera strip");
            const QQuickItem* const controlButton = findItem(_rootItem, QStringLiteral("photoVideoControl_trackingButton"));
            QVERIFY(controlButton);
            QVERIFY2(!controlButton->isVisible(), "The camera controls still have a tracking button");

            const auto buttonColor = [this, &buttonName] { return findItem(_rootItem, buttonName)->property("backgroundColor").value<QColor>(); };
            const QColor offColor = buttonColor();
            QCOMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
            QVERIFY(clickButton(buttonName));
            QTRY_COMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_CHOOSING);
            // The strip has nothing else then than how to choose the target
            const QQuickItem* const message = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip_trackingMessage"));
            QVERIFY2(message, "Not told how to choose a target");
            QCOMPARE(message->property("text").toString(), QStringLiteral("Click a target or drag a box around it"));
            QVERIFY(findVisibleItem(_rootItem, buttonName));
            const QStringList otherNames{QStringLiteral("flyViewCameraStrip_video"), QStringLiteral("flyViewCameraStrip_zoom"), QStringLiteral("flyViewCameraStrip_settingsIcon")};
            for (const QString& name : otherNames) {
                QVERIFY2(!findVisibleItem(_rootItem, name, 0), qPrintable(name));
            }
            const QColor choosingColor = buttonColor();
            QCOMPARE_NE(choosingColor, offColor);

            camera->startTrackingPoint(QPointF(0.5, 0.5), 0.05);
            QCOMPARE_NE(buttonColor(), offColor);
            QCOMPARE_NE(buttonColor(), choosingColor);
            QVERIFY(!message->isVisible());
            for (const QString& name : otherNames) {
                QVERIFY2(findVisibleItem(_rootItem, name), qPrintable(name));
            }

            VideoManager::instance()->setFullScreen(true);
            QVERIFY2(!findVisibleItem(_rootItem, buttonName, 0), "Tracking button in the hidden strip");
            QVERIFY_NO_FAILURE(_clickCameraControlsTab());
            QVERIFY2(findVisibleItem(_rootItem, buttonName), "Tracking button hidden in full screen");
            QVERIFY(clickButton(buttonName));
            QTRY_COMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
            QCOMPARE(buttonColor(), offColor);

            // Hiding the strip while choosing leaves how to choose and the button to end it
            QVERIFY(clickButton(buttonName));
            QTRY_COMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_CHOOSING);
            QVERIFY_NO_FAILURE(_clickCameraControlsTab());
            QVERIFY(message->isVisible());
            QVERIFY(clickButton(buttonName));
            QTRY_COMPARE(camera->trackingState(), MavlinkCameraControlInterface::TRACKING_OFF);
            QTRY_VERIFY(!findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip"), 0));
            VideoManager::instance()->setFullScreen(false);

            // A lost target is reported in the same place, for a while
            emit camera->trackingLost();
            QVERIFY(message->isVisible());
            QCOMPARE(message->property("text").toString(), QStringLiteral("Target lost"));
            QTRY_VERIFY_WITH_TIMEOUT(!message->isVisible(), TestTimeout::longMs());
        });
}

void FlyViewCameraZoomUITest::_testFullScreenReleasesVirtualJoysticks()
{
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));
    AppSettings* const settings = SettingsManager::instance()->appSettings();
    settings->virtualJoystick()->setRawValue(true);
    settings->virtualJoystickAutoCenterThrottle()->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        QVERIFY_NO_FAILURE(flyView().showVideo());
                        const QQuickItem* const button = findVisibleItem(_rootItem, kToolStripTab);
                        QVERIFY(button);
                        const QList<QQuickItem*> pads = flyView().joystickPads();
                        QCOMPARE(pads.size(), 2);
                        const auto xAxis = [&pads](int pad) { return pads.at(pad)->property("xAxis").toDouble(); };
                        const auto yAxis = [&pads](int pad) { return pads.at(pad)->property("yAxis").toDouble(); };
                        const double yCenters[] = {yAxis(0), yAxis(1)};

                        const auto padCenter = [](const QQuickItem* pad) { return pad->mapToScene(QPointF(pad->width() / 2, pad->height() / 2)).toPoint(); };
                        const QPoint thumbs[] = {padCenter(pads.at(0)), padCenter(pads.at(1))};
                        const int offset = qRound(pads.at(0)->width() / 4);
                        const QPoint deflection(offset, -offset);
                        const QPoint finger = button->mapToScene(button->boundingRect().center()).toPoint();

                        QPointingDevice* const touchScreen = QTest::createTouchDevice();
                        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                        touch.press(0, thumbs[0]).press(1, thumbs[1]).commit();
                        QTRY_VERIFY(pads.at(0)->property("touchActive").toBool() && pads.at(1)->property("touchActive").toBool());
                        touch.move(0, thumbs[0] + deflection).move(1, thumbs[1] + deflection).commit();
                        for (const int pad : {0, 1}) {
                            QTRY_COMPARE_GT(xAxis(pad), 0.2);
                            QTRY_COMPARE_GT(yAxis(pad), yCenters[pad] + 0.1);
                        }

                        // A third finger's tap on the button hides the joysticks from under the thumbs.
                        touch.stationary(0).stationary(1).press(2, finger).commit();
                        touch.stationary(0).stationary(1).release(2, finger).commit();
                        QTRY_VERIFY(VideoManager::instance()->fullScreen());
                        const auto verifyCentered = [&] {
                            for (const int pad : {0, 1}) {
                                QVERIFY(!pads.at(pad)->property("touchActive").toBool());
                                QCOMPARE(xAxis(pad), 0.0);
                                QCOMPARE(yAxis(pad), yCenters[pad]);
                            }
                        };
                        QVERIFY_NO_FAILURE(verifyCentered());

                        touch.release(0, thumbs[0] + deflection).release(1, thumbs[1] + deflection).commit();
                        VideoManager::instance()->setFullScreen(false);
                        QTRY_VERIFY(pads.at(0)->isVisible());
                        QVERIFY_NO_FAILURE(verifyCentered());
                    });
}

void FlyViewCameraZoomUITest::_testVirtualJoystickThrottleFollowsLayout_data()
{
    QTest::addColumn<bool>("setting");
    QTest::addColumn<bool>("centers");
    QTest::newRow("auto-center") << true << true;
    QTest::newRow("hold-throttle") << false << false;
}

void FlyViewCameraZoomUITest::_testVirtualJoystickThrottleFollowsLayout()
{
    QFETCH(bool, setting);
    QFETCH(bool, centers);
    if (!FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassPX4)) {
        QSKIP("PX4 support not registered in this build");
    }

    AppSettings* const settings = SettingsManager::instance()->appSettings();
    Fact* const leftHanded = settings->virtualJoystickLeftHandedMode();
    settings->virtualJoystick()->setRawValue(true);
    settings->virtualJoystickAutoCenterThrottle()->setRawValue(setting);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this, leftHanded, centers](QPointer<MockLink>, Vehicle*) {
                        QList<QQuickItem*> pads;
                        QVERIFY_TRUE_WAIT((pads = flyView().joystickPads()).size() == 2, TestTimeout::mediumMs());

                        for (const bool leftHandedMode : {false, true}) {
                            leftHanded->setRawValue(leftHandedMode);
                            QQuickItem* const throttle = pads.at(leftHandedMode ? 1 : 0);
                            QQuickItem* const pitch = pads.at(leftHandedMode ? 0 : 1);
                            QTRY_COMPARE(throttle->property("yAxisReCenter").toBool(), centers);
                            QTRY_VERIFY(pitch->property("yAxisReCenter").toBool());

                            QVERIFY(throttle->setProperty("stickPositionY", throttle->height() * 0.25));
                            QVERIFY(pitch->setProperty("stickPositionY", pitch->height() * 0.25));
                            QVERIFY(QMetaObject::invokeMethod(throttle, "reCenter"));
                            QVERIFY(QMetaObject::invokeMethod(pitch, "reCenter"));
                            QCOMPARE(throttle->property("yAxis").toDouble(), centers ? 0.5 : 0.75);
                            QCOMPARE(pitch->property("yAxis").toDouble(), 0.0);

                            QQuickItem* const joystick = throttle->parentItem();
                            QVERIFY(joystick);
                            QTRY_COMPARE(joystick->property("throttleYAxisValue").toDouble(), centers ? 0.5 : 0.75);
                            QVERIFY(QMetaObject::invokeMethod(joystick, "keepYAxisWhileChanged"));
                            QCOMPARE(throttle->property("stickPositionY").toDouble(), throttle->height() * (centers ? 0.5 : 0.25));
                        }
                    });
}
