#pragma once

#include <memory>

#include "MockJoystick.h"
#include "UnitTest.h"

/// Unit tests for JoystickManager
///
/// Tests the manager's ability to discover joysticks, track active joystick,
/// handle hot-plug events, and emit appropriate signals.
class JoystickManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void cleanup() override;

    void _hotPlugTest();
    void _instanceIdReuseNameMismatchManagerTest();
    void _rawJoystickModeToggleRecreatesJoystickTest_data();
    void _rawJoystickModeToggleRecreatesJoystickTest();
    void _rawJoystickModeUncheckListedDeviceTest();
    void _rawJoystickModeFlapCoalescesTest();
    void _sensorUpdateRoutesToCorrectSignalsTest();
    void _multipleControllerManagementTest();
    void _linkedGroupMembersTest();
    void _commandActionsTest();
    void _runCommandActionTest();
    void _runRestCommandActionTest();
    void _runCommandActionErrorsTest();
    void _runRestCommandActionTlsTest();

private:
    void _refreshJoysticks(JoystickManager* manager);
    bool _waitForJoystickNames(JoystickManager* manager, const QStringList& expectedNames, int timeoutMs = TestTimeout::mediumMs());
    /// Attaches a mock joystick and waits for the manager to list it
    bool _addMock(std::unique_ptr<MockJoystick>& mock, const QString& name);
    /// Attaches a virtual gamepad that cleanup() detaches; returns its instance id, or -1
    int _createGamepad(const QString& name, quint16 vendorId = 0, quint16 productId = 0);

    /// Cached probe result for whether the SDL backend exposes multiple concurrent
    /// virtual joysticks. Evaluated once in initTestCase(); subsequent multi-joystick
    /// tests use this instead of burning a 1s timeout each before QSKIP.
    ///   < 0  = not yet probed   0 = unsupported   > 0 = supported
    int _multiJoystickSupport = -1;
    bool _multiJoysticksSupported();

    std::unique_ptr<MockJoystick> _mockJoystick1;
    std::unique_ptr<MockJoystick> _mockJoystick2;
    QList<int> _virtualIds;
};
