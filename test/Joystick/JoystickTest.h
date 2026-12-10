#pragma once

#include <QtCore/QMap>

#include <memory>

#include "Joystick.h"
#include "UnitTest.h"

class MockJoystick;
class JoystickSDL;

/// Integration tests for JoystickSDL using SDL virtual joystick
///
/// These tests create real virtual joysticks via SDL and verify that
/// JoystickSDL correctly discovers and reads input from them.
class JoystickTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void init() override;
    void cleanup() override;

    // Discovery tests
    void _discoverVirtualJoystickTest();
    void _multipleJoysticksTest();
    void _discoverOffMainThreadTest();

    // Identity tests
    void _joystickIdentityTest();
    void _joystickCapabilitiesTest();

    // Axis reading tests
    void _readAxisValuesTest();
    void _axisRangeTest();
    void _axisUpdateDueTest();

    // Button reading tests
    void _readButtonStatesTest();
    void _buttonPressReleaseSequenceTest();

    // Hat reading tests
    void _readHatDirectionsTest();

    // Polling/update tests
    void _pollingUpdatesValuesTest();

    // Calibration tests
    void _calibrationDataTest();
    void _adjustRangeTest();
    void _adjustRangeToRcOverridePwmTest();
    void _calibrationFromRecordedRangeTest_data();
    void _calibrationFromRecordedRangeTest();
    void _axisCalibrationTest();
    void _axisTrimTest();
    void _axisMixTest();
    void _axisAssignmentSaveLoadTest();
    void _axisCalibrationCancelTest();
    void _axisReversedTest();
    void _axisCalibrationInvalidArgumentsTest();
    void _axisMixFunctionNamesTest();
    void _axisMixPreviewWithoutMixTest();
    void _axisMixInvalidStoredAxisTest();
    void _axisCalibrationFromPollingTest();
    void _commandButtonActionTest();

    // Error handling tests
    void _invalidAxisIndexTest();
    void _invalidButtonIndexTest();
    void _zeroCapabilityJoystickTest();

    // Hot-plug tests
    void _joystickDisconnectTest();
    void _instanceIdReuseNameMismatchTest();
    void _staleCacheDeletedAfterRediscoverTest();

    // Hat-to-button mapping tests
    void _hatButtonMappingTest();
    void _hatMutualExclusionTest();

    // Button action tests
    void _buttonActionAssignmentTest();
    void _buttonAssignmentEditorListsAssignedButtonsInOrderTest();
    void _buttonAssignmentEditorAddAssignsSelectedButtonTest();
    void _buttonAssignmentEditorRowEditsApplyImmediatelyTest();
    void _buttonAssignmentEditorFollowsJoystickChangeTest();
    void _buttonActionUnknownActionPreservedTest();
    void _buttonActionUnknownActionSaveRoundTripTest();
    void _buttonActionAvailableListRebuildTest();

    // Connection state tests
    void _connectionStateTest();

    // Player index tests
    void _playerIndexTest();

    // Gamepad binding query tests
    void _gamepadBindingQueryTest();

    // Raw joystick mode tests (#11017)
    void _rcTransmitterForcedRawModeTest();
    void _rawJoystickUserOverrideTest();
    void _rawJoystickExplicitGamepadOverrideTest();
    void _rawJoystickCalibratedDeviceKeepsGamepadModeTest();
    void _rawJoystickButtonAssignedDeviceKeepsGamepadModeTest();

private:
    JoystickSDL* _findJoystickByInstanceId(int instanceId);
    void _pumpEvents();
    /// Creates and discovers a virtual racing wheel with pedals, reported as one device
    JoystickSDL* _createWheel(const QString& name, int axisCount);
    static void _seedButtonActionSetting(const QString &joystickName, int buttonIndex, const QString &actionName);
    static void _seedRawJoystickSetting(const QString& joystickName, bool rawJoystick);

    std::unique_ptr<MockJoystick> _mockJoystick;
    QMap<QString, Joystick*> _discoveredJoysticks;
};
