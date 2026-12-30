#pragma once

#include "BaseClasses/VehicleTest.h"

/// ArduPilot motor identification routine against an ArduCopter MockLink
class APMMotorIdentificationControllerTest : public VehicleTest
{
    Q_OBJECT

public:
    explicit APMMotorIdentificationControllerTest(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_ARDUPILOTMEGA);
        setWaitFor(WaitFor::Parameters);
    }

private slots:
    void _noLayoutWithoutFrame();
    void _triSkipsTailServo();
    void _minPositionGap_data();
    void _minPositionGap();
    void _identify();
    void _ignoresUnavailablePositions();
    void _ignoresSelectionBeforeMotorPulsed();
    void _cancelStopsPulsingMotor();
    void _startRejectsInvalidThrottle();
    void _cancelsWhenMotorTestRejected();
    void _cancelsOnCommunicationLost();
    void _cancelWithoutPrimaryLink();
    void _rejectsStartAndRemapWhileRunning();
    void _destructorStopsPulsingMotor();
    void _remapMotors();
    void _remapRejectedWhileArmed();

private:
    void _setFrame(int frameClass, int frameType);
    void _setParam(const QString& name, int value);
    int _intParam(const QString& name) const;
    /// @return true: the last command MockLink received is a motor test with these values
    bool _lastMotorTestIs(int motor, int throttlePercent, int timeoutSecs) const;
};
