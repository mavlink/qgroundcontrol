#include "FlyViewCameraCaptureUITest.h"

#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "CameraTestHelpers.h"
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

            QVERIFY(!_panel().page(CameraPanelItems::kCamera, 0));
            QVERIFY(clickButton(freeName));
            QVERIFY2(_panel().page(CameraPanelItems::kCamera), "Clicking the camera strip did not open the camera settings");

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
                    [this](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        QGCCameraManager* const cameraManager = vehicle->cameraManager();
                        QVERIFY(cameraManager);
                        QTRY_VERIFY(cameraManager->currentCameraInstance());

                        const QString gearName = QStringLiteral("flyViewCameraStrip_settingsIcon");
                        QVERIFY2(findVisibleItem(_rootItem, gearName), "No camera strip to open the camera settings from");
                        QVERIFY(clickButton(gearName));
                        QVERIFY2(_panel().page(CameraPanelItems::kCamera), "Clicking the strip's gear did not open the camera settings");
                        QVERIFY2(!_panel().tabButton(CameraPanelItems::kGimbal, 0), "Gimbal tab shown without a gimbal");

                        // The camera goes with the vehicle, and so must its settings
                        disconnectMockLink();
                        QTRY_VERIFY2(!_panel().page(CameraPanelItems::kCamera, 0), "The camera settings stayed open after the vehicle was lost");
                    });
}

void FlyViewCameraCaptureUITest::_testCameraPanelOpensAtTabOfWhatWasClicked()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionEnableGimbal); },
                    [this](QPointer<MockLink>, Vehicle* vehicle) {
                        QVERIFY(findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip_gimbal")));
                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_gimbal")));
                        QVERIFY(_panel().page(CameraPanelItems::kGimbal));
                        QVERIFY(!_panel().page(CameraPanelItems::kCamera, 0));

                        const QString gimbalStatusName = QStringLiteral("cameraPanel_gimbalStatus");
                        QVERIFY(!findVisibleItem(_rootItem, gimbalStatusName, 0));
                        Gimbal* const gimbal = vehicle->gimbalController()->activeGimbal();
                        QVERIFY(gimbal);
                        gimbal->setRetracted(true);
                        QVERIFY(findVisibleItem(_rootItem, gimbalStatusName, 0));
                        gimbal->setRetracted(false);

                        QTest::keyClick(_window, Qt::Key_Escape);
                        QTRY_VERIFY(!_panel().page(CameraPanelItems::kGimbal, 0));

                        const QQuickItem* const strip = findVisibleItem(_rootItem, QStringLiteral("flyViewCameraStrip"));
                        QVERIFY(strip);
                        QVERIFY(clickButton(QStringLiteral("flyViewCameraStrip_settingsIcon")));
                        QVERIFY(_panel().page(CameraPanelItems::kCamera));

                        // Below the strip and within the window, also with a tab too tall for the room there, which
                        // scrolls
                        const QQuickItem* const panel = findVisibleItem(_rootItem, QStringLiteral("cameraPanel"));
                        const QQuickItem* const drawer = findVisibleItem(_rootItem, QStringLiteral("indicatorDrawerFlickable"));
                        QVERIFY(panel && drawer);
                        const auto belowStrip = [this, strip, drawer] {
                            const QRectF rect = sceneRect(drawer);
                            return (rect.top() >= sceneRect(strip).bottom()) && (rect.bottom() <= _window->height());
                        };
                        QTRY_VERIFY(belowStrip());
                        QVERIFY(_panel().openTab(CameraPanelItems::kGimbal));
                        QTRY_COMPARE_GT(panel->height(), drawer->height());
                        QTRY_VERIFY(belowStrip());

                        // Also as the window's height changes
                        const int windowHeight = _window->height();
                        for (const int height : {windowHeight - 60, windowHeight}) {
                            _window->resize(_window->width(), height);
                            QTRY_COMPARE(_window->contentItem()->height(), height);
                            QTRY_VERIFY(belowStrip());
                        }
                        QVERIFY(_panel().openTab(CameraPanelItems::kVideo));
                        QVERIFY(!_panel().page(CameraPanelItems::kGimbal, 0));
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
                        MavlinkCameraControlInterface* const camera = CameraTest::selectCamera(vehicle);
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
                        const auto overlap = [strip, toolStrip] { return sceneRect(strip).intersected(sceneRect(toolStrip)); };
                        QTRY_VERIFY(!overlap().isEmpty());
                        QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, overlap().center().toPoint());
                        QVERIFY2(!_panel().page(CameraPanelItems::kCamera, 0), "The camera strip took a click on the tool strip");
                    });
}
