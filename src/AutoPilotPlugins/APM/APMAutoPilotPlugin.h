#pragma once

#include "AutoPilotPlugin.h"

class APMAirframeComponent;
class APMAirspeedComponent;
class APMFlightModesComponent;
class APMRadioComponent;
class APMTuningComponent;
class APMAdvancedTuningCopterComponent;
class APMFailsafesComponent;
class APMFlightBehaviorComponent;
class APMReturnLandComponent;
class APMCollisionComponent;
class APMPortsComponent;
class APMSensorsComponent;
class APMESCComponent;
class APMBatteryComponent;
class APMMotorComponent;
class APMGimbalComponent;
class APMLightsComponent;
class APMSubFrameComponent;
class APMServoComponent;
class ESP8266Component;
class APMHeliComponent;
class APMLoggingComponent;
class APMRemoteSupportComponent;
class APMFollowComponent;
class JoystickComponent;
class ScriptingComponent;
class Vehicle;

/// \brief This is the AutoPilotPlugin implementation for the MAV_AUTOPILOT_ARDUPILOT type.
///
class APMAutoPilotPlugin : public AutoPilotPlugin
{
    Q_OBJECT

public:
    explicit APMAutoPilotPlugin(Vehicle* vehicle, QObject* parent = nullptr);
    ~APMAutoPilotPlugin();

    const QVariantList& vehicleComponents() override;
    QString prerequisiteSetup(VehicleComponent* component) const override;

protected:
    bool _incorrectParameterVersion = false;  ///< true: parameter version incorrect, setup not allowed
    APMAirframeComponent* _airframeComponent = nullptr;
    APMAirspeedComponent* _airspeedComponent = nullptr;
    APMGimbalComponent* _gimbalComponent = nullptr;
    APMLightsComponent* _lightsComponent = nullptr;
    APMSubFrameComponent* _subFrameComponent = nullptr;
    APMFlightModesComponent* _flightModesComponent = nullptr;
    APMServoComponent* _servoComponent = nullptr;
    APMBatteryComponent* _batteryComponent = nullptr;
    APMESCComponent* _escComponent = nullptr;
    APMMotorComponent* _motorComponent = nullptr;
    APMRadioComponent* _radioComponent = nullptr;
    APMFailsafesComponent* _failsafesComponent = nullptr;
    APMReturnLandComponent* _returnLandComponent = nullptr;
    APMCollisionComponent* _collisionComponent = nullptr;
    APMFlightBehaviorComponent* _flightBehaviorComponent = nullptr;
    APMPortsComponent* _portsComponent = nullptr;
    APMSensorsComponent* _sensorsComponent = nullptr;
    APMTuningComponent* _tuningComponent = nullptr;
    APMAdvancedTuningCopterComponent* _advancedTuningCopterComponent = nullptr;
    ESP8266Component* _esp8266Component = nullptr;
    APMHeliComponent* _heliComponent = nullptr;
    APMLoggingComponent* _loggingComponent = nullptr;
    APMRemoteSupportComponent* _apmRemoteSupportComponent = nullptr;
    APMFollowComponent* _followComponent = nullptr;
    JoystickComponent* _joystickComponent = nullptr;
    ScriptingComponent* _scriptingComponent = nullptr;

#ifndef QGC_NO_SERIAL_LINK
private slots:
    /// Executed when the Vehicle is parameter ready. It checks for the service bulletin against Cube Blacks.
    void _checkForBadCubeBlack(bool parametersReady);
#endif

private:
    QVariantList _components;
};
