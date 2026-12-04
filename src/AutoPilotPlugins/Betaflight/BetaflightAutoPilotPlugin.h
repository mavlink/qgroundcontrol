#pragma once

#include "AutoPilotPlugin.h"

class BetaflightSafetyComponent;
class JoystickComponent;

class BetaflightAutoPilotPlugin : public AutoPilotPlugin
{
    Q_OBJECT

public:
    explicit BetaflightAutoPilotPlugin(Vehicle* vehicle, QObject* parent = nullptr);

    const QVariantList& vehicleComponents() final;

    QString prerequisiteSetup(VehicleComponent* /*component*/) const final { return QString(); }

private:
    QVariantList _components;
    BetaflightSafetyComponent* _safetyComponent = nullptr;
    JoystickComponent* _joystickComponent = nullptr;
};
