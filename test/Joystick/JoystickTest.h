#pragma once

#include <memory>

#include <QtCore/QList>
#include <QtCore/QMap>

#include "Joystick.h"
#include "MockJoystick.h"
#include "UnitTest.h"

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
    void cleanup() override;

    void _discoverVirtualJoystickTest();
    void _multipleJoysticksTest();
    void _discoverOffMainThreadTest();
    void _readAxisValuesTest();
    void _axisUpdateDueTest();
    void _readButtonStatesTest();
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
    void _invalidIndexTest();
    void _zeroCapabilityJoystickTest();
    void _instanceIdReuseNameMismatchTest();
    void _staleCacheDeletedAfterRediscoverTest();
    void _hatMutualExclusionTest();
    void _buttonActionAssignmentTest();
    void _buttonAssignmentEditorListsAssignedButtonsInOrderTest();
    void _buttonAssignmentEditorAddAssignsSelectedButtonTest();
    void _buttonAssignmentEditorDetectSelectsPressedButtonTest();
    void _buttonAssignmentEditorDetectTimesOutTest();
    void _buttonAssignmentEditorRowEditsApplyImmediatelyTest();
    void _buttonAssignmentEditorFollowsJoystickChangeTest();
    void _gamepadButtonLabelsTest_data();
    void _gamepadButtonLabelsTest();
    void _rawJoystickButtonLabelsTest();
    void _buttonActionUnknownActionPreservedTest();
    void _renamedButtonActionConvertedTest_data();
    void _renamedButtonActionConvertedTest();
    // Raw joystick mode (#11017)
    void _rcTransmitterForcedRawModeTest();
    void _rawJoystickUserOverrideTest();
    void _rawJoystickStoredStateKeepsGamepadModeTest_data();
    void _rawJoystickStoredStateKeepsGamepadModeTest();

private:
    JoystickSDL* _findJoystickByInstanceId(int instanceId);
    /// Rediscovers and returns the joystick with @p instanceId, or nullptr
    JoystickSDL* _discover(int instanceId);
    /// Attaches a mock joystick as _mockJoystick and discovers it
    JoystickSDL* _createDiscovered(const QString& name, int axisCount = 6, int buttonCount = 16, int hatCount = 1);
    /// Attaches a virtual gamepad that cleanup() detaches, and discovers it
    JoystickSDL* _createVirtualGamepad(const QString& name, quint16 vendorId = 0, quint16 productId = 0);
    static void _seedButtonActionSetting(const QString& joystickName, int buttonIndex, const QString& actionName);
    static void _seedRawJoystickSetting(const QString& joystickName, bool rawJoystick);

    std::unique_ptr<MockJoystick> _mockJoystick;
    QList<int> _virtualIds;
    QMap<QString, Joystick*> _discoveredJoysticks;
};
