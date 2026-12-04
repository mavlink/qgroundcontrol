#include "BetaflightAutoPilotPlugin.h"

#include "BetaflightSafetyComponent.h"
#include "JoystickComponent.h"
#include "ParameterManager.h"
#include "Vehicle.h"

BetaflightAutoPilotPlugin::BetaflightAutoPilotPlugin(Vehicle* vehicle, QObject* parent)
    : AutoPilotPlugin(vehicle, parent)
{}

const QVariantList& BetaflightAutoPilotPlugin::vehicleComponents()
{
    if (_components.isEmpty() && _vehicle && _vehicle->parameterManager()->parametersReady()) {
        _safetyComponent = new BetaflightSafetyComponent(_vehicle, this, this);
        _safetyComponent->setupTriggerSignals();
        _components.append(QVariant::fromValue(static_cast<VehicleComponent*>(_safetyComponent)));

        _joystickComponent = new JoystickComponent(_vehicle, this, this);
        _joystickComponent->setupTriggerSignals();
        _components.append(QVariant::fromValue(static_cast<VehicleComponent*>(_joystickComponent)));
    }
    return _components;
}
