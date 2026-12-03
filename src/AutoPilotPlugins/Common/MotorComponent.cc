#include "MotorComponent.h"

MotorComponent::MotorComponent(Vehicle *vehicle, AutoPilotPlugin *autopilot, QObject *parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Motors"))
{
    _motorTestTimer.setSingleShot(true);
    (void) connect(&_motorTestTimer, &QTimer::timeout, this, &MotorComponent::motorTestActiveChanged);
}

void MotorComponent::motorTestStarted(int timeoutSecs)
{
    const bool wasActive = motorTestActive();
    _motorTestTimer.start(timeoutSecs * 1000);
    if (!wasActive) {
        emit motorTestActiveChanged();
    }
}

void MotorComponent::motorTestStopped()
{
    if (motorTestActive()) {
        _motorTestTimer.stop();
        emit motorTestActiveChanged();
    }
}
