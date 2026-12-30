#include "VehicleWaitState.h"

#include "VehicleStateMachine.h"

Vehicle* VehicleWaitState::vehicle() const
{
    const auto* const vehicleMachine = qobject_cast<const VehicleStateMachine*>(machine());
    return vehicleMachine ? vehicleMachine->vehicle() : nullptr;
}

Vehicle* VehicleWaitState::vehicleOrWarn(const QLoggingCategory& (*category)()) const
{
    Vehicle* const stateVehicle = vehicle();
    if (!stateVehicle) {
        qCWarning(category) << "No vehicle available" << stateName();
    }
    return stateVehicle;
}
