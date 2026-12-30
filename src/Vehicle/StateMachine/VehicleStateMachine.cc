#include "VehicleStateMachine.h"

#include "Vehicle.h"

VehicleStateMachine::VehicleStateMachine(const QString& machineName, Vehicle* vehicle, QObject* parent, RuntimeScheduler* scheduler)
    : QGCStateMachine(machineName, parent, scheduler)
    , _vehicle(vehicle)
{
    if (_vehicle) {
        // States check vehicle() for null, so a machine that outlives its vehicle must not keep the pointer
        connect(_vehicle, &QObject::destroyed, this, [this]() { _vehicle = nullptr; });
    }
}
