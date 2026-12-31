#pragma once

#include "InitialConnectStateMachine.h"

class Vehicle;

class VehiclePlanBindings
{
public:
    static InitialConnectStateMachine::PlanRequests bind(Vehicle& vehicle, bool startsInitialConnect);
};
