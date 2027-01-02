#include "CameraSectionTest.h"

#include "AppSettings.h"
#include "CameraSection.h"
#include "MissionCommandTree.h"
#include "MissionCommandUIInfo.h"
#include "MultiSignalSpy.h"
#include "PlanMasterController.h"
#include "QGCMAVLink.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "UnitTest.h"

void CameraSectionTest::init()
{
    SectionTest::init();
    _cameraSection = _simpleItem->cameraSection();
    MultiSignalSpy* cameraSpy = nullptr;
    _createSpy(_cameraSection, &cameraSpy);
    _spyCamera.reset(cameraSpy);
    QVERIFY(_spyCamera);
    MultiSignalSpy* sectionSpy = nullptr;
    SectionTest::_createSpy(_cameraSection, &sectionSpy);
    _spySection.reset(sectionSpy);
    QVERIFY(_spySection);
    _validGimbalItem = new SimpleMissionItem(
        planController(),
        false,                                                                            // flyView
        MissionItem(0, MAV_CMD_DO_MOUNT_CONTROL, MAV_FRAME_MISSION, 10.1234, 0, 20.1234,  // pitch, roll, yaw
                    0, 0, 0,                                                              // alt, lat, lon (all 0 since unused)
                    MAV_MOUNT_MODE_MAVLINK_TARGETING,                                     // control gimbal with pitch, roll, yaw settings
                    true, false));
    _validTimeItem = new SimpleMissionItem(
        planController(),
        false,                         // flyView
        MissionItem(0, MAV_CMD_IMAGE_START_CAPTURE, MAV_FRAME_MISSION,
                    0,                 // Reserved, must be 0
                    48,                // time interval
                    0,                 // 0 = capture forever
                    0, NAN, NAN, NAN,  // Reserved
                    true, false));
    _validDistanceItem = new SimpleMissionItem(
        planController(),
        false,           // flyView
        MissionItem(0, MAV_CMD_DO_SET_CAM_TRIGG_DIST, MAV_FRAME_MISSION,
                    72,  // trigger distance
                    0,   // not shutter integration
                    1,   // trigger immediately
                    0, 0, 0, 0, true, false));
    _validStartVideoItem = new SimpleMissionItem(
        planController(),
        false,                                      // flyView
        MissionItem(0,                              // sequence number
                    MAV_CMD_VIDEO_START_CAPTURE, MAV_FRAME_MISSION,
                    0,                              // Reserved (Set to 0)
                    VIDEO_CAPTURE_STATUS_INTERVAL,  // CAMERA_CAPTURE_STATUS (default to every 5 seconds)
                    0, 0, NAN, NAN, NAN,            // param 3-7 not used
                    true,                           // autocontinue
                    false));                        // isCurrentItem
    _validCameraPhotoModeItem = new SimpleMissionItem(
        planController(),
        false,                                                   // flyView
        MissionItem(0,                                           // sequence number
                    MAV_CMD_SET_CAMERA_MODE, MAV_FRAME_MISSION,
                    0,                                           // Reserved (Set to 0)
                    CAMERA_MODE_IMAGE, NAN, NAN, NAN, NAN, NAN,  // param 3-7 reserved
                    true,                                        // autocontinue
                    false));                                     // isCurrentItem
    _validCameraVideoModeItem = new SimpleMissionItem(
        planController(),
        false,                                                   // flyView
        MissionItem(0,                                           // sequence number
                    MAV_CMD_SET_CAMERA_MODE, MAV_FRAME_MISSION,
                    0,                                           // Reserved (Set to 0)
                    CAMERA_MODE_VIDEO, NAN, NAN, NAN, NAN, NAN,  // param 3-7 reserved
                    true,                                        // autocontinue
                    false));                                     // isCurrentItem
    _validCameraSurveyPhotoModeItem = new SimpleMissionItem(
        planController(),
        false,                                                          // flyView
        MissionItem(0,                                                  // sequence number
                    MAV_CMD_SET_CAMERA_MODE, MAV_FRAME_MISSION,
                    0,                                                  // Reserved (Set to 0)
                    CAMERA_MODE_IMAGE_SURVEY, NAN, NAN, NAN, NAN, NAN,  // param 3-7 reserved
                    true,                                               // autocontinue
                    false));                                            // isCurrentItem
    _validTakePhotoItem = new SimpleMissionItem(
        planController(),
        false,                      // flyView
        MissionItem(0, MAV_CMD_IMAGE_START_CAPTURE, MAV_FRAME_MISSION,
                    0,              // Reserved (Set to 0)
                    0,              // Interval (none)
                    1,              // Take 1 photo
                    0,              // Sequence id not used
                    NAN, NAN, NAN,  // param 5-7 reserved
                    true,           // autoContinue
                    false));        // isCurrentItem
    _validStopVideoItem = createValidStopVideoItem(planController());
    _validStopDistanceItem = createValidStopDistanceItem(planController());
    _validStopTimeItem = createValidStopTimeItem(planController());
}

void CameraSectionTest::cleanup()
{
    _spyCamera.reset();
    _spySection.reset();
    _cameraSection = nullptr;
    SectionTest::cleanup();
    // Deletion of planController() will delete these obects
    _validGimbalItem = nullptr;
    _validDistanceItem = nullptr;
    _validTimeItem = nullptr;
    _validStartVideoItem = nullptr;
    _validStopVideoItem = nullptr;
    _validStopDistanceItem = nullptr;
    _validStopTimeItem = nullptr;
    _validTakePhotoItem = nullptr;
    _validCameraPhotoModeItem = nullptr;
    _validCameraVideoModeItem = nullptr;
    _validCameraSurveyPhotoModeItem = nullptr;
}

void CameraSectionTest::_testDirty()
{
    // Check for dirty not signalled if same value
    _cameraSection->setSpecifyGimbal(_cameraSection->specifyGimbal());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    _cameraSection->setSpecifyCameraMode(_cameraSection->specifyCameraMode());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    _cameraSection->gimbalPitch()->setRawValue(_cameraSection->gimbalPitch()->rawValue());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    _cameraSection->gimbalYaw()->setRawValue(_cameraSection->gimbalPitch()->rawValue());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    _cameraSection->cameraAction()->setRawValue(_cameraSection->cameraAction()->rawValue());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    _cameraSection->cameraPhotoIntervalTime()->setRawValue(_cameraSection->cameraPhotoIntervalTime()->rawValue());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    _cameraSection->cameraPhotoIntervalDistance()->setRawValue(_cameraSection->cameraPhotoIntervalDistance()->rawValue());
    QVERIFY(_spySection->noneEmitted());
    QCOMPARE(_cameraSection->dirty(), false);
    // Check for no duplicate dirty signalling on change
    _cameraSection->setSpecifyGimbal(!_cameraSection->specifyGimbal());
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_spySection->argument<bool>("dirtyChanged"), true);
    QCOMPARE(_cameraSection->dirty(), true);
    _spySection->clearAllSignals();
    _cameraSection->setSpecifyGimbal(!_cameraSection->specifyGimbal());
    QVERIFY(_spySection->notEmitted("dirtyChanged"));
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(!_cameraSection->specifyCameraMode());
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_spySection->argument<bool>("dirtyChanged"), true);
    QCOMPARE(_cameraSection->dirty(), true);
    _spySection->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(!_cameraSection->specifyCameraMode());
    QVERIFY(_spySection->notEmitted("dirtyChanged"));
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    // dirty SHOULD NOT change if pitch or yaw is changed while specifyGimbal IS NOT set
    _cameraSection->setSpecifyGimbal(false);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->gimbalPitch()->setRawValue(_cameraSection->gimbalPitch()->rawValue().toDouble() + 1);
    _cameraSection->gimbalYaw()->setRawValue(_cameraSection->gimbalYaw()->rawValue().toDouble() + 1);
    QVERIFY(_spySection->notEmitted("dirtyChanged"));
    QCOMPARE(_cameraSection->dirty(), false);
    // dirty SHOULD change if pitch or yaw is changed while specifyGimbal IS set
    _cameraSection->setSpecifyGimbal(true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->gimbalPitch()->setRawValue(_cameraSection->gimbalPitch()->rawValue().toDouble() + 1);
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->gimbalYaw()->setRawValue(_cameraSection->gimbalYaw()->rawValue().toDouble() + 1);
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    // Check the remaining items that should set dirty bit
    _cameraSection->cameraAction()->setRawValue(_cameraSection->cameraAction()->rawValue().toInt() + 1);
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_spySection->argument<bool>("dirtyChanged"), true);
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->cameraPhotoIntervalTime()->setRawValue(_cameraSection->cameraPhotoIntervalTime()->rawValue().toInt() + 1);
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_spySection->argument<bool>("dirtyChanged"), true);
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->cameraPhotoIntervalDistance()->setRawValue(_cameraSection->cameraPhotoIntervalDistance()->rawValue().toDouble() + 1);
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_spySection->argument<bool>("dirtyChanged"), true);
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
    _cameraSection->cameraMode()->setRawValue(_cameraSection->cameraMode()->rawValue().toInt() == 0 ? 1 : 0);
    QVERIFY(_spySection->emittedOnce("dirtyChanged"));
    QCOMPARE(_spySection->argument<bool>("dirtyChanged"), true);
    QCOMPARE(_cameraSection->dirty(), true);
    _cameraSection->setDirty(false);
    _spySection->clearAllSignals();
}

void CameraSectionTest::_testSettingsAvailable()
{
    // No settings specified to start
    QVERIFY(_cameraSection->cameraAction()->rawValue().toInt() == CameraSection::CameraActionNone);
    QCOMPARE(_cameraSection->specifyGimbal(), false);
    QCOMPARE(_cameraSection->settingsSpecified(), false);
    // Check correct reaction to specify methods on/off
    _cameraSection->setSpecifyGimbal(true);
    QCOMPARE(_cameraSection->specifyGimbal(), true);
    QCOMPARE(_cameraSection->settingsSpecified(), true);
    QVERIFY(_spyCamera->emittedOnce("specifyGimbalChanged"));
    QCOMPARE(_spyCamera->argument<bool>("specifyGimbalChanged"), true);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
    QCOMPARE(_spySection->argument<bool>("settingsSpecifiedChanged"), true);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyGimbal(false);
    QCOMPARE(_cameraSection->specifyGimbal(), false);
    QCOMPARE(_cameraSection->settingsSpecified(), false);
    QVERIFY(_spyCamera->emittedOnce("specifyGimbalChanged"));
    QCOMPARE(_spyCamera->argument<bool>("specifyGimbalChanged"), false);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
    QCOMPARE(_spySection->argument<bool>("settingsSpecifiedChanged"), false);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(true);
    QCOMPARE(_cameraSection->specifyCameraMode(), true);
    QCOMPARE(_cameraSection->settingsSpecified(), true);
    QVERIFY(_spyCamera->emittedOnce("specifyCameraModeChanged"));
    QCOMPARE(_spyCamera->argument<bool>("specifyCameraModeChanged"), true);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
    QCOMPARE(_spySection->argument<bool>("settingsSpecifiedChanged"), true);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(false);
    QCOMPARE(_cameraSection->specifyCameraMode(), false);
    QCOMPARE(_cameraSection->settingsSpecified(), false);
    QVERIFY(_spyCamera->emittedOnce("specifyCameraModeChanged"));
    QCOMPARE(_spyCamera->argument<bool>("specifyCameraModeChanged"), false);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
    QCOMPARE(_spySection->argument<bool>("settingsSpecifiedChanged"), false);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    // Check correct reaction to cameraAction on/off
    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotosIntervalTime);
    QVERIFY(_cameraSection->cameraAction()->rawValue().toInt() == CameraSection::TakePhotosIntervalTime);
    QCOMPARE(_cameraSection->settingsSpecified(), true);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
    QCOMPARE(_spySection->argument<bool>("settingsSpecifiedChanged"), true);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);
    QVERIFY(_cameraSection->cameraAction()->rawValue().toInt() == CameraSection::CameraActionNone);
    QCOMPARE(_cameraSection->settingsSpecified(), false);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
    QCOMPARE(_spySection->argument<bool>("settingsSpecifiedChanged"), false);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    // Check that there is not multiple signalling of settingsSpecified
    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotosIntervalTime);
    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotosIntervalTime);
    _cameraSection->setSpecifyGimbal(true);
    QVERIFY(_spySection->emittedOnce("settingsSpecifiedChanged"));
}

void CameraSectionTest::_checkAvailable()
{
    MissionItem missionItem(
        1,           // sequence number
        MAV_CMD_NAV_TAKEOFF, MAV_FRAME_GLOBAL_RELATIVE_ALT,
        10.1234567,  // param 1-7
        20.1234567, 30.1234567, 40.1234567, 50.1234567, 60.1234567, 70.1234567,
        true,        // autoContinue
        false);      // isCurrentItem
    SimpleMissionItem* item = new SimpleMissionItem(planController(), false /* flyView */, missionItem);
    QVERIFY(item->cameraSection());
    QCOMPARE(item->cameraSection()->available(), false);
}

void CameraSectionTest::_testItemCount()
{
    // No settings specified to start
    QCOMPARE(_cameraSection->itemCount(), 0);
    // Check specify methods
    _cameraSection->setSpecifyGimbal(true);
    QCOMPARE(_cameraSection->itemCount(), 1);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    QCOMPARE(_spySection->argument<int>("itemCountChanged"), 1);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyGimbal(false);
    QCOMPARE(_cameraSection->itemCount(), 0);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    QCOMPARE(_spySection->argument<int>("itemCountChanged"), 0);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(true);
    QCOMPARE(_cameraSection->itemCount(), 1);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    QCOMPARE(_spySection->argument<int>("itemCountChanged"), 1);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(false);
    QCOMPARE(_cameraSection->itemCount(), 0);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    QCOMPARE(_spySection->argument<int>("itemCountChanged"), 0);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyGimbal(true);
    _cameraSection->setSpecifyCameraMode(true);
    QCOMPARE(_cameraSection->itemCount(), 2);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyGimbal(false);
    _cameraSection->setSpecifyCameraMode(false);
    QCOMPARE(_cameraSection->itemCount(), 0);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    // Check camera actions
    QList<int> rgCameraActions;
    rgCameraActions << CameraSection::TakePhotosIntervalTime << CameraSection::TakePhotoIntervalDistance << CameraSection::StopTakingPhotos << CameraSection::TakeVideo
                    << CameraSection::StopTakingVideo << CameraSection::TakePhoto;
    for (int cameraAction : rgCameraActions) {
        TEST_DEBUG(QStringLiteral("camera action %1").arg(cameraAction));
        // Reset
        _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);
        QCOMPARE(_cameraSection->itemCount(), 0);
        _spySection->clearAllSignals();
        _spyCamera->clearAllSignals();
        // Set to new action
        _cameraSection->cameraAction()->setRawValue(cameraAction);
        const int expectedCount = (cameraAction == CameraSection::StopTakingPhotos) ? CameraSection::stopTakingPhotosCommandCount() : 1;
        QCOMPARE(_cameraSection->itemCount(), expectedCount);
        QVERIFY(_spySection->emitted("itemCountChanged"));
        QCOMPARE(_spySection->argument<int>("itemCountChanged"), expectedCount);
        _spySection->clearAllSignals();
        _spyCamera->clearAllSignals();
    }
    // Reset
    _cameraSection->setSpecifyGimbal(false);
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);
    QCOMPARE(_cameraSection->itemCount(), 0);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    // Check both camera action and gimbal set
    _cameraSection->setSpecifyGimbal(true);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotosIntervalTime);
    QCOMPARE(_cameraSection->itemCount(), 2);
    QVERIFY(_spySection->emitted("itemCountChanged"));
    QCOMPARE(_spySection->argument<int>("itemCountChanged"), 2);
    _spySection->clearAllSignals();
    _spyCamera->clearAllSignals();
}

void CameraSectionTest::_testAppendSectionItems()
{
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection));

    _cameraSection->setSpecifyGimbal(true);
    _cameraSection->gimbalPitch()->setRawValue(_validGimbalItem->missionItem().param1());
    _cameraSection->gimbalYaw()->setRawValue(_validGimbalItem->missionItem().param3());
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validGimbalItem->missionItem()}));
    _cameraSection->setSpecifyGimbal(false);

    _cameraSection->setSpecifyCameraMode(true);
    _cameraSection->cameraMode()->setRawValue(CAMERA_MODE_IMAGE);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validCameraPhotoModeItem->missionItem()}));

    _cameraSection->cameraMode()->setRawValue(CAMERA_MODE_VIDEO);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validCameraVideoModeItem->missionItem()}));

    _cameraSection->cameraMode()->setRawValue(CAMERA_MODE_IMAGE_SURVEY);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validCameraSurveyPhotoModeItem->missionItem()}));
    _cameraSection->setSpecifyCameraMode(false);

    // Test camera actions
    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhoto);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validTakePhotoItem->missionItem()}));
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);

    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotosIntervalTime);
    _cameraSection->cameraPhotoIntervalTime()->setRawValue(_validTimeItem->missionItem().param2());
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validTimeItem->missionItem()}));
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);

    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotoIntervalDistance);
    _cameraSection->cameraPhotoIntervalDistance()->setRawValue(_validDistanceItem->missionItem().param1());
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validDistanceItem->missionItem()}));
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);

    _cameraSection->cameraAction()->setRawValue(CameraSection::TakeVideo);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validStartVideoItem->missionItem()}));
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);

    _cameraSection->cameraAction()->setRawValue(CameraSection::StopTakingVideo);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validStopVideoItem->missionItem()}));
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);

    _cameraSection->cameraAction()->setRawValue(CameraSection::StopTakingPhotos);
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validStopDistanceItem->missionItem(), &_validStopTimeItem->missionItem()}));
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);

    // Test multiple
    _cameraSection->setSpecifyGimbal(true);
    _cameraSection->gimbalPitch()->setRawValue(_validGimbalItem->missionItem().param1());
    _cameraSection->gimbalYaw()->setRawValue(_validGimbalItem->missionItem().param3());
    _cameraSection->cameraAction()->setRawValue(CameraSection::TakePhotosIntervalTime);
    _cameraSection->cameraPhotoIntervalTime()->setRawValue(_validTimeItem->missionItem().param2());
    _cameraSection->setSpecifyCameraMode(true);
    _cameraSection->cameraMode()->setRawValue(CAMERA_MODE_IMAGE);
    // Camera mode must precede the gimbal and capture commands.
    QVERIFY_NO_FAILURE(_checkSectionItems(*_cameraSection, {&_validCameraPhotoModeItem->missionItem(), &_validGimbalItem->missionItem(), &_validTimeItem->missionItem()}));
    _cameraSection->setSpecifyGimbal(false);
}

void CameraSectionTest::_verifyScanAccepts(const SimpleMissionItem* validItem)
{
    // A scan which accepts an item deletes it
    auto* const item = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
    item->missionItem() = validItem->missionItem();
    QmlObjectListModel visualItems;
    visualItems.append(item);
    QCOMPARE(_cameraSection->scanForSection(&visualItems, 0), true);
    QCOMPARE(visualItems.count(), 0);
    QCOMPARE(_cameraSection->settingsSpecified(), true);
}

void CameraSectionTest::_verifyScanRejects(const SimpleMissionItem* validItem, void (MissionItem::*setParam)(double), double value)
{
    SimpleMissionItem item(planController(), false /* flyView */, validItem->missionItem());
    (item.missionItem().*setParam)(value);
    QmlObjectListModel visualItems;
    visualItems.append(&item);
    QCOMPARE(_cameraSection->scanForSection(&visualItems, 0), false);
    QCOMPARE(visualItems.count(), 1);
    QCOMPARE(_cameraSection->settingsSpecified(), false);
}

void CameraSectionTest::_testScanForGimbalSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_DO_MOUNT_CONTROL
    Mission Param #1	pitch (WIP: DEPRECATED: or lat in degrees) depending on mount mode.
    Mission Param #2	roll (WIP: DEPRECATED: or lon in degrees) depending on mount mode.
    Mission Param #3	yaw (WIP: DEPRECATED: or alt in meters) depending on mount mode.
    Mission Param #4	WIP: alt in meters depending on mount mode.
    Mission Param #5	WIP: latitude in degrees * 1E7, set if appropriate mount mode.
    Mission Param #6	WIP: longitude in degrees * 1E7, set if appropriate mount mode.
    Mission Param #7	MAV_MOUNT_MODE enum value
    */
    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validGimbalItem));
    QCOMPARE(_cameraSection->specifyGimbal(), true);
    QCOMPARE(_cameraSection->gimbalPitch()->rawValue().toDouble(), _validGimbalItem->missionItem().param1());
    QCOMPARE(_cameraSection->gimbalYaw()->rawValue().toDouble(), _validGimbalItem->missionItem().param3());
    _cameraSection->setSpecifyGimbal(false);
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validGimbalItem, &MissionItem::setParam2, 10));                      // roll is not supported, should be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validGimbalItem, &MissionItem::setParam4, 10));                      // alt is not supported, should be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validGimbalItem, &MissionItem::setParam5, 10));                      // lat is not supported, should be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validGimbalItem, &MissionItem::setParam6, 10));                      // lon is not supported, should be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validGimbalItem, &MissionItem::setParam7, MAV_MOUNT_MODE_RETRACT));  // Only MAV_MOUNT_MODE_MAVLINK_TARGETING supported
    QCOMPARE(_cameraSection->specifyGimbal(), false);
}

void CameraSectionTest::_testScanForCameraModeSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_SET_CAMERA_MODE
    Mission Param #1	Reserved (Set to 0)
    Mission Param #2	Camera mode (0: photo mode, 1: video mode)
    Mission Param #3	Reserved (all remaining params)
    */
    for (const SimpleMissionItem* const validItem : {_validCameraPhotoModeItem, _validCameraVideoModeItem}) {
        QVERIFY_NO_FAILURE(_verifyScanAccepts(validItem));
        QCOMPARE(_cameraSection->specifyCameraMode(), true);
        QCOMPARE(_cameraSection->cameraMode()->rawValue().toDouble(), validItem->missionItem().param2());
        _cameraSection->setSpecifyCameraMode(false);
    }
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validCameraPhotoModeItem, &MissionItem::setParam1, 10));                            // Reserved (must be 0)
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validCameraPhotoModeItem, &MissionItem::setParam2, CAMERA_MODE_IMAGE_SURVEY + 1));  // not a mode
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validCameraPhotoModeItem, &MissionItem::setParam3, 0));                             // should be NaN
    QCOMPARE(_cameraSection->specifyCameraMode(), false);
}

void CameraSectionTest::_testScanForPhotoIntervalTimeSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_IMAGE_START_CAPTURE	WIP: Start image capture sequence. Sends CAMERA_IMAGE_CAPTURED after each capture.
    Mission Param #1	Reserved (Set to 0)
    Mission Param #2	Duration between two consecutive pictures (in seconds)
    Mission Param #3	Number of images to capture total - 0 for unlimited capture
*/
    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validTimeItem));
    QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::TakePhotosIntervalTime);
    QCOMPARE(_cameraSection->cameraPhotoIntervalTime()->rawValue().toInt(), (int) _validTimeItem->missionItem().param2());
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validTimeItem, &MissionItem::setParam3, 10));  // must be 0 for unlimited
}

void CameraSectionTest::_testScanForPhotoIntervalDistanceSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_DO_SET_CAM_TRIGG_DIST	Mission command to set camera trigger distance for this flight. The camera is
    trigerred each time this distance is exceeded. This command can also be used to set the shutter integration time for
    the camera. Mission Param #1	Camera trigger distance (meters). 0 to stop triggering. Mission Param #2	Camera
    shutter integration time (milliseconds). -1 or 0 to ignore Mission Param #3	Trigger camera once immediately. (0 = no
    trigger, 1 = trigger) Mission Param #4	Empty Mission Param #5	Empty Mission Param #6	Empty Mission Param #7
    Empty
    */
    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validDistanceItem));
    QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::TakePhotoIntervalDistance);
    QCOMPARE(_cameraSection->cameraPhotoIntervalDistance()->rawValue().toInt(), (int) _validDistanceItem->missionItem().param1());
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam1, -1));   // must be >= 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam2, 10));   // must be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam3, 0));    // must be 1
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam4, 100));  // must be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam5, 10));   // must be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam6, 10));   // must be 0
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validDistanceItem, &MissionItem::setParam7, 10));   // must be 0
}

void CameraSectionTest::_testScanForStartVideoSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_VIDEO_START_CAPTURE	WIP: Starts video capture (recording)
    Mission Param #1	Reserved (Set to 0)
    Mission Param #2	Frequency CAMERA_CAPTURE_STATUS messages should be sent while recording (0 for no messages,
    otherwise frequency in Hz) Mission Param #3	Reserved
    */
    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validStartVideoItem));
    QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::TakeVideo);
    // A downloaded item has the interval as a float, or 0 from ArduPilot which doesn't store it
    for (const double interval : {static_cast<double>(static_cast<float>(VIDEO_CAPTURE_STATUS_INTERVAL)), 0.0}) {
        SimpleMissionItem downloadedItem(planController(), false /* flyView */, _validStartVideoItem->missionItem());
        downloadedItem.missionItem().setParam2(interval);
        _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);
        QVERIFY_NO_FAILURE(_verifyScanAccepts(&downloadedItem));
        QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::TakeVideo);
    }
    // Earlier versions of QGC sent NaN for the target camera
    SimpleMissionItem noCameraItem(planController(), false /* flyView */, _validStartVideoItem->missionItem());
    noCameraItem.missionItem().setParam3(qQNaN());
    QVERIFY_NO_FAILURE(_verifyScanAccepts(&noCameraItem));
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validStartVideoItem, &MissionItem::setParam3, 1));                                  // must target all cameras
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validStartVideoItem, &MissionItem::setParam1, 10));                                 // Reserved (must be 0)
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validStartVideoItem, &MissionItem::setParam2, VIDEO_CAPTURE_STATUS_INTERVAL + 1));  // must be VIDEO_CAPTURE_STATUS_INTERVAL or 0
}

void CameraSectionTest::_testScanForStopVideoSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_VIDEO_STOP_CAPTURE	Stop the current video capture (recording)
    Mission Param #1 Reserved (Set to 0)
    */
    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validStopVideoItem));
    QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::StopTakingVideo);
    // Earlier versions of QGC sent NaN for the target camera
    SimpleMissionItem noCameraItem(planController(), false /* flyView */, _validStopVideoItem->missionItem());
    noCameraItem.missionItem().setParam2(qQNaN());
    QVERIFY_NO_FAILURE(_verifyScanAccepts(&noCameraItem));
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validStopVideoItem, &MissionItem::setParam2, 1));   // must target all cameras
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validStopVideoItem, &MissionItem::setParam1, 10));  // must be 0
}

void CameraSectionTest::_testScanForStopPhotoSection()
{
    QCOMPARE(_cameraSection->available(), true);
    int scanIndex = 0;
    QmlObjectListModel visualItems;
    _commonScanTest(_cameraSection);
    SimpleMissionItem* newValidStopDistanceItem = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
    SimpleMissionItem* newValidStopTimeItem = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
    newValidStopDistanceItem->missionItem() = _validStopDistanceItem->missionItem();
    newValidStopTimeItem->missionItem() = _validStopTimeItem->missionItem();
    visualItems.append(newValidStopDistanceItem);
    visualItems.append(newValidStopTimeItem);
    QCOMPARE(_cameraSection->scanForSection(&visualItems, scanIndex), true);
    QCOMPARE(visualItems.count(), 0);
    QCOMPARE(_cameraSection->settingsSpecified(), true);
    QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::StopTakingPhotos);
    visualItems.clear();
    // Out of order commands
    SimpleMissionItem validStopDistanceItem(planController(), false /* flyView */, false /* forLoad */);
    SimpleMissionItem validStopTimeItem(planController(), false /* flyView */, false /* forLoad */);
    validStopDistanceItem.missionItem() = _validStopDistanceItem->missionItem();
    validStopTimeItem.missionItem() = _validStopTimeItem->missionItem();
    visualItems.append(&validStopTimeItem);
    visualItems.append(&validStopDistanceItem);
    QCOMPARE(_cameraSection->scanForSection(&visualItems, scanIndex), false);
    QCOMPARE(visualItems.count(), 2);
    QCOMPARE(_cameraSection->settingsSpecified(), false);
    visualItems.clear();
}

void CameraSectionTest::_testScanForTakePhotoSection()
{
    _commonScanTest(_cameraSection);
    /*
    MAV_CMD_IMAGE_START_CAPTURE	WIP: Start image capture sequence. Sends CAMERA_IMAGE_CAPTURED after each capture.
    Mission Param #1	Reserved (Set to 0)
    Mission Param #2	Duration between two consecutive pictures (in seconds)
    Mission Param #3	Number of images to capture total - 0 for unlimited capture
    Mission Param #4	0 Unused sequence id
    */
    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validTakePhotoItem));
    QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::TakePhoto);
    QVERIFY_NO_FAILURE(_verifyScanRejects(_validTakePhotoItem, &MissionItem::setParam3, 10));  // must be 1 for single photo
}

void CameraSectionTest::_validateItemScan(SimpleMissionItem* validItem)
{
    QVERIFY(_cameraSection->settingsSpecified());
    if (validItem == _validGimbalItem) {
        QCOMPARE(_cameraSection->specifyGimbal(), true);
        QCOMPARE(_cameraSection->gimbalPitch()->rawValue().toDouble(), validItem->missionItem().param1());
        QCOMPARE(_cameraSection->gimbalYaw()->rawValue().toDouble(), validItem->missionItem().param3());
    } else if (validItem == _validDistanceItem) {
        QCOMPARE(_cameraSection->cameraAction()->rawValue().toInt(), (int) CameraSection::TakePhotoIntervalDistance);
        QCOMPARE(_cameraSection->cameraPhotoIntervalDistance()->rawValue().toInt(), (int) _validDistanceItem->missionItem().param1());
    } else if (validItem == _validTimeItem) {
    } else if (validItem == _validStartVideoItem) {
    } else if (validItem == _validStopVideoItem) {
    } else if (validItem == _validTakePhotoItem) {
    } else if (validItem == _validCameraPhotoModeItem) {
    } else if (validItem == _validCameraVideoModeItem) {
    }
}

void CameraSectionTest::_resetSection()
{
    _cameraSection->gimbalYaw()->setRawValue(0);
    _cameraSection->gimbalPitch()->setRawValue(0);
    _cameraSection->setSpecifyGimbal(false);
    _cameraSection->cameraPhotoIntervalTime()->setRawValue(0);
    _cameraSection->cameraPhotoIntervalDistance()->setRawValue(0);
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);
    _cameraSection->cameraMode()->setRawValue(CAMERA_MODE_IMAGE);
    _cameraSection->setSpecifyCameraMode(false);
}

/// Test that we can scan the commands associated with the camera section in various orders/combinations.
void CameraSectionTest::_testScanForMultipleItems()
{
    QCOMPARE(_cameraSection->available(), true);
    int scanIndex = 0;
    QmlObjectListModel visualItems;
    _commonScanTest(_cameraSection);
    QList<SimpleMissionItem*> rgCameraItems;
    rgCameraItems << _validGimbalItem << _validCameraPhotoModeItem << _validCameraVideoModeItem;
    QList<SimpleMissionItem*> rgActionItems;
    rgActionItems << _validDistanceItem << _validTimeItem << _validStartVideoItem << _validStopVideoItem << _validTakePhotoItem;
    // Camera action followed by gimbal/mode
    for (SimpleMissionItem* actionItem : rgActionItems) {
        for (SimpleMissionItem* cameraItem : rgCameraItems) {
            SimpleMissionItem* item1 = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
            item1->missionItem() = actionItem->missionItem();
            SimpleMissionItem* item2 = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
            item2->missionItem() = cameraItem->missionItem();
            visualItems.append(item1);
            visualItems.append(item2);
            // qCDebug(UnitTestLog) << MissionCommandTree::instance()->getUIInfo(_controllerVehicle,
            // QGCMAVLink::VehicleClassGeneric, (MAV_CMD)item1->command())->rawName() <<
            // MissionCommandTree::instance()->getUIInfo(_controllerVehicle, QGCMAVLink::VehicleClassGeneric,
            // (MAV_CMD)item2->command())->rawName();
            scanIndex = 0;
            QCOMPARE(_cameraSection->scanForSection(&visualItems, scanIndex), true);
            _validateItemScan(cameraItem);
            _resetSection();
            visualItems.clearAndDeleteContents();
        }
    }
    // Gimbal/Mode followed by camera action
    for (SimpleMissionItem* actionItem : rgCameraItems) {
        for (SimpleMissionItem* cameraItem : rgActionItems) {
            SimpleMissionItem* item1 = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
            item1->missionItem() = actionItem->missionItem();
            SimpleMissionItem* item2 = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
            item2->missionItem() = cameraItem->missionItem();
            visualItems.append(item1);
            visualItems.append(item2);
            TEST_DEBUG(MissionCommandTree::instance()->getUIInfo(_controllerVehicle, QGCMAVLink::VehicleClassGeneric, (MAV_CMD) item1->command())->rawName() + QStringLiteral(" ") +
                       MissionCommandTree::instance()->getUIInfo(_controllerVehicle, QGCMAVLink::VehicleClassGeneric, (MAV_CMD) item2->command())->rawName());
            scanIndex = 0;
            QCOMPARE(_cameraSection->scanForSection(&visualItems, scanIndex), true);
            _validateItemScan(cameraItem);
            _resetSection();
            visualItems.clearAndDeleteContents();
        }
    }
}

void CameraSectionTest::_testSpecifiedGimbalValuesChanged()
{
    // specifiedGimbal[Yaw|Pitch]Changed SHOULD NOT signal if values are changed when specifyGimbal IS NOT set
    _cameraSection->setSpecifyGimbal(false);
    _spyCamera->clearAllSignals();
    _cameraSection->gimbalYaw()->setRawValue(_cameraSection->gimbalYaw()->rawValue().toDouble() + 1);
    QVERIFY(_spyCamera->notEmitted("specifiedGimbalYawChanged"));
    _cameraSection->gimbalPitch()->setRawValue(_cameraSection->gimbalPitch()->rawValue().toDouble() + 1);
    QVERIFY(_spyCamera->notEmitted("specifiedGimbalPitchChanged"));
    // specifiedGimbal[Yaw|Pitch]Changed SHOULD signal if values are changed when specifyGimbal IS set
    _cameraSection->setSpecifyGimbal(true);
    _spyCamera->clearAllSignals();
    _cameraSection->gimbalYaw()->setRawValue(_cameraSection->gimbalYaw()->rawValue().toDouble() + 1);
    QVERIFY(_spyCamera->emittedOnce("specifiedGimbalYawChanged"));
    _spyCamera->clearAllSignals();
    _cameraSection->gimbalPitch()->setRawValue(_cameraSection->gimbalPitch()->rawValue().toDouble() + 1);
    QVERIFY(_spyCamera->emittedOnce("specifiedGimbalPitchChanged"));
}

SimpleMissionItem* CameraSectionTest::createValidStopVideoItem(PlanMasterController* masterController)
{
    return new SimpleMissionItem(masterController,
                                 false,  // flyView
                                 MissionItem(0, MAV_CMD_VIDEO_STOP_CAPTURE, MAV_FRAME_MISSION, 0, 0, 0, 0, qQNaN(), qQNaN(), qQNaN(), true, false));
}

SimpleMissionItem* CameraSectionTest::createValidStopDistanceItem(PlanMasterController* masterController)
{
    return new SimpleMissionItem(masterController,
                                 false,  // flyView
                                 MissionItem(0, MAV_CMD_DO_SET_CAM_TRIGG_DIST, MAV_FRAME_MISSION, 0, 0, 0, 0, 0, 0, 0, true, false));
}

SimpleMissionItem* CameraSectionTest::createValidStopTimeItem(PlanMasterController* masterController)
{
    return new SimpleMissionItem(masterController,
                                 false,  // flyView
                                 MissionItem(1, MAV_CMD_IMAGE_STOP_CAPTURE, MAV_FRAME_MISSION, 0, 0, 0, 0, qQNaN(), qQNaN(), qQNaN(), true, false));
}

SimpleMissionItem* CameraSectionTest::createInvalidStopVideoItem(PlanMasterController* masterController)
{
    SimpleMissionItem* invalidSimpleItem = createValidStopVideoItem(masterController);
    invalidSimpleItem->missionItem().setParam1(10);  // must be  0 to be valid for scan
    return invalidSimpleItem;
}

SimpleMissionItem* CameraSectionTest::createInvalidStopDistanceItem(PlanMasterController* masterController)
{
    SimpleMissionItem* invalidSimpleItem = createValidStopDistanceItem(masterController);
    invalidSimpleItem->missionItem().setParam2(-1);  // Should be 0
    return invalidSimpleItem;
}

SimpleMissionItem* CameraSectionTest::createInvalidStopTimeItem(PlanMasterController* masterController)
{
    SimpleMissionItem* invalidSimpleItem = createValidStopTimeItem(masterController);
    invalidSimpleItem->missionItem().setParam1(1);  // Should be 0
    return invalidSimpleItem;
}

void CameraSectionTest::_testSupportedByFirmware_data()
{
    QTest::addColumn<int>("firmwareClass");
    QTest::addColumn<bool>("commandsSupported");
    QTest::addColumn<bool>("cameraModeSupported");

    QTest::newRow("PX4") << int(QGCMAVLink::FirmwareClassPX4) << true << true;
    QTest::newRow("ArduPilot") << int(QGCMAVLink::FirmwareClassArduPilot) << true << false;
    QTest::newRow("Betaflight") << int(QGCMAVLink::FirmwareClassBetaflight) << false << false;
    QTest::newRow("no command list") << int(QGCMAVLink::FirmwareClassGeneric) << true << false;
}

void CameraSectionTest::_testSupportedByFirmware()
{
    QFETCH(int, firmwareClass);
    QFETCH(bool, commandsSupported);
    QFETCH(bool, cameraModeSupported);

    if ((firmwareClass == QGCMAVLink::FirmwareClassArduPilot) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    if ((firmwareClass == QGCMAVLink::FirmwareClassBetaflight) && !betaflightFirmwareSupported()) {
        QSKIP("Betaflight support not registered in this build");
    }

    Fact* const firmwareFact = SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass();
    // Start from another firmware so that every row changes it
    firmwareFact->setRawValue(firmwareClass == QGCMAVLink::FirmwareClassPX4 ? QGCMAVLink::FirmwareClassBetaflight : QGCMAVLink::FirmwareClassPX4);
    _spyCamera->clearAllSignals();
    firmwareFact->setRawValue(firmwareClass);

    QVERIFY(_spyCamera->emitted("supportedChanged"));
    QCOMPARE(_cameraSection->supported(), commandsSupported);
    QCOMPARE(_cameraSection->cameraActionSupported(), commandsSupported);
    QCOMPARE(_cameraSection->gimbalSupported(), commandsSupported);
    QCOMPARE(_cameraSection->cameraModeSupported(), cameraModeSupported);
}

/// Commands the firmware doesn't support still load into the section, which then offers them so they can be removed
void CameraSectionTest::_testUnsupportedSettingsInPlanStaySupported()
{
    if (!betaflightFirmwareSupported()) {
        QSKIP("Betaflight support not registered in this build");
    }

    SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::FirmwareClassBetaflight);
    QVERIFY(!_cameraSection->supported());

    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validGimbalItem));
    QVERIFY(_cameraSection->gimbalSupported());
    QVERIFY(!_cameraSection->cameraActionSupported());
    QVERIFY(_cameraSection->supported());

    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyGimbal(false);
    QVERIFY(_spyCamera->emitted("supportedChanged"));
    QVERIFY(!_cameraSection->supported());

    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validTimeItem));
    QVERIFY(_cameraSection->cameraActionSupported());
    QVERIFY(!_cameraSection->gimbalSupported());

    _spyCamera->clearAllSignals();
    _cameraSection->cameraAction()->setRawValue(CameraSection::CameraActionNone);
    QVERIFY(_spyCamera->emitted("supportedChanged"));
    QVERIFY(!_cameraSection->supported());

    QVERIFY_NO_FAILURE(_verifyScanAccepts(_validCameraPhotoModeItem));
    QVERIFY(_cameraSection->cameraModeSupported());
    QVERIFY(!_cameraSection->cameraActionSupported());
    QVERIFY(!_cameraSection->gimbalSupported());

    _spyCamera->clearAllSignals();
    _cameraSection->setSpecifyCameraMode(false);
    QVERIFY(_spyCamera->emitted("supportedChanged"));
    QVERIFY(!_cameraSection->supported());
}

UT_REGISTER_TEST(CameraSectionTest)
