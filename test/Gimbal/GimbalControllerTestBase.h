#pragma once

#include <QtTest/QTest>

#include "BaseClasses/VehicleTestManualConnect.h"
#include "GimbalController.h"
#include "MockLinkGimbal.h"

class Gimbal;

/// Shared fixture for GimbalController tests: connects a PX4 MockLink with a gimbal and waits for discovery.
class GimbalControllerTestBase : public VehicleTestManualConnect
{
    Q_OBJECT

protected slots:
    void init() override;

protected:
    /// Window for proving that no command reaches the gimbal. A sent command arrives within a few event-loop turns,
    /// and the window spans several unit-test rate resend periods.
    static int noCommandWindowMs() { return static_cast<int>(5 * GimbalController::timings.rateResend.count()); }

    GimbalController* gimbalController() const;
    Gimbal* activeGimbal() const;
    MockLinkGimbal* mockGimbal() const;

    /// Pins vehicle heading and gimbal body yaw, pushes one attitude status and waits for QGC to ingest it.
    void _pushAttitude(float vehicleHeadingDeg, float gimbalYawDeg, MockLinkGimbal::DeltaYawMode mode, float deltaYawDeg, bool earthFrame = false);

    static bool _near(float actual, float expected, float tolerance = 0.1f);
    static QString _describe(const char* what, float actual, float expected);

private:
    float _pitchMarker = 0.0f;
};

/// _pushAttitude() verifies internally; QtTest's QVERIFY only returns from the helper, so callers must bail out too.
#define PUSH_ATTITUDE(...) QVERIFY_NO_FAILURE(_pushAttitude(__VA_ARGS__))

Q_DECLARE_METATYPE(MockLinkGimbal::DeltaYawMode)
