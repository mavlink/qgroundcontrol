#include <utility>

#include "Vehicle.h"
#include "VehicleStateMachine.h"

VehicleStateContext Vehicle::stateContext()
{
    return {
        .owner = this,
        .vehicle = this,
        .commands = _mavCmdQueue,
        .requests = _reqMsgCoord,
        .onCommandResult =
            [this](QObject* receiver, VehicleStateContext::CommandResult handler) { return connect(this, &Vehicle::mavCommandResult, receiver, std::move(handler)); },
        .onMessageReceived =
            [this](QObject* receiver, VehicleStateContext::MessageReceived handler) { return connect(this, &Vehicle::mavlinkMessageReceived, receiver, std::move(handler)); },
    };
}

VehicleStateMachine::VehicleStateMachine(const QString& machineName, Vehicle* vehicle, QObject* parent, RuntimeScheduler* scheduler)
    : VehicleStateMachine(machineName, vehicle ? vehicle->stateContext() : VehicleStateContext{}, parent, scheduler)
{}
