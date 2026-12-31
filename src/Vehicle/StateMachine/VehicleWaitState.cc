#include "VehicleWaitState.h"

#include "VehicleStateMachine.h"

Vehicle* VehicleWaitState::vehicle() const
{
    const auto* const vehicleMachine = qobject_cast<const VehicleStateMachine*>(machine());
    return vehicleMachine ? vehicleMachine->vehicle() : nullptr;
}

const VehicleStateContext* VehicleWaitState::vehicleContext() const
{
    const auto* const vehicleMachine = qobject_cast<const VehicleStateMachine*>(machine());
    return vehicleMachine ? vehicleMachine->context() : nullptr;
}

const VehicleStateContext* VehicleWaitState::contextOrWarn(const QLoggingCategory& (*category)()) const
{
    const auto* const context = vehicleContext();
    if (!context) {
        qCWarning(category) << "No vehicle available" << stateName();
    }
    return context;
}

Vehicle* VehicleWaitState::vehicleOrWarn(const QLoggingCategory& (*category)()) const
{
    Vehicle* const stateVehicle = vehicle();
    if (!stateVehicle) {
        qCWarning(category) << "No vehicle available" << stateName();
    }
    return stateVehicle;
}
