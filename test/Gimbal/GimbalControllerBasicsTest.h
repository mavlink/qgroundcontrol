#pragma once

#include "GimbalControllerTestBase.h"

/// Discovery, capability, control-arbitration and command-path coverage for GimbalController via MockLink.
class GimbalControllerBasicsTest : public GimbalControllerTestBase
{
    Q_OBJECT

private slots:
    void _testDiscovery();
    void _testCapabilityFlags();
    void _testControlArbitration();
    void _testWideGcsSystemIdBlocksControl();
    void _testYawLockRoundTrip();
    void _testPointAtPicture_data();
    void _testPointAtPicture();
    void _testDragPicture();
    void _testCommandPaths();
    void _testAngleCommandKeepsMeasuredPitch();
    void _testCenterAndTilt90YawLock_data();
    void _testCenterAndTilt90YawLock();
    void _testJoystickRateSlots();
    void _testControlLostWhileTurning_data();
    void _testControlLostWhileTurning();
    void _testJoystickLostWhileTurning_data();
    void _testJoystickLostWhileTurning();
    void _testRateCommand();
};
