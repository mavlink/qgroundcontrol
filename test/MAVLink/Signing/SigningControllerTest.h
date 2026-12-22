#pragma once

#include "UnitTest.h"

class SigningControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void cleanupTestCase() override;
    void cleanup() override;

    void _testInitialState();
    void _testReentryRejected();
    void _testEnableTimeoutFails();
    void _testDisableTimeoutVehicleUnreachable();
    void _testDestructorDuringEnableDetaches();
    void _testDestructorDuringDisableRestoresStrictCallback();
    void _testCancelDuringPendingEnable();
    void _testCancelDuringPendingDisable();
    void _testBadSignatureAlertThreshold();
    void _testBadSignatureAlertResetOnOk();
    void _testKeyAutoDetected();
    void _testStateOn();
    void _testPermanentListenerSurvivesMultipleCycles();
    void _testCancelOnIdleNoOp();
    void _testExpectedSysIdScopedToPendingOp();
    void _testWallClockTimerRefreshesAfterEnable();
};
