#pragma once

#include "QGCStateMachine.h"

class Vehicle;

/// \brief QGCStateMachine for a sequence that talks to a vehicle, which its states ask it for
///
class VehicleStateMachine : public QGCStateMachine
{
    Q_OBJECT
    Q_DISABLE_COPY(VehicleStateMachine)

public:
    /// @param scheduler As for QGCStateMachine
    VehicleStateMachine(const QString& machineName, Vehicle* vehicle, QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr);

    /// @return The vehicle, nullptr if the machine has none or the vehicle has been destroyed
    Vehicle* vehicle() const { return _vehicle; }

private:
    Vehicle* _vehicle = nullptr;
};
