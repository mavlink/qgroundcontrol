#include <utility>

#include "Vehicle.h"
#include "VehicleStateMachine.h"

VehicleStateMachine::VehicleStateMachine(const QString& machineName, Vehicle* vehicle, QObject* parent, RuntimeScheduler* scheduler)
    : VehicleStateMachine(
          machineName,
          VehicleStateContext{
              .owner = vehicle,
              .commands = vehicle ? vehicle->_mavCmdQueue : nullptr,
              .requests = vehicle ? vehicle->_reqMsgCoord : nullptr,
              .onCommandResult =
                  [vehicle](QObject* receiver, VehicleStateContext::CommandResult handler) { return connect(vehicle, &Vehicle::mavCommandResult, receiver, std::move(handler)); },
              .onMessageReceived =
                  [vehicle](QObject* receiver, VehicleStateContext::MessageReceived handler) {
                      return connect(vehicle, &Vehicle::mavlinkMessageReceived, receiver, std::move(handler));
                  },
          },
          parent, scheduler)
{
    _vehicle = vehicle;
}
