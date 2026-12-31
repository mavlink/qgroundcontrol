#pragma once

#include "WaitStateBase.h"

class Vehicle;
struct VehicleStateContext;

/// \brief Base class of the states that wait for something from the vehicle of their VehicleStateMachine
///
class VehicleWaitState : public WaitStateBase
{
    Q_OBJECT
    Q_DISABLE_COPY(VehicleWaitState)

public:
    /// @return The vehicle of the machine, nullptr if it has none or is not a VehicleStateMachine
    Vehicle* vehicle() const;

protected:
    using WaitStateBase::WaitStateBase;

    const VehicleStateContext* vehicleContext() const;
    const VehicleStateContext* contextOrWarn(const QLoggingCategory& (*category)() = QGCStateMachineLog) const;

    /// @return vehicle(). Without one, a warning that names the state is logged to @a category, for a state that
    ///         fails because it has none.
    Vehicle* vehicleOrWarn(const QLoggingCategory& (*category)() = QGCStateMachineLog) const;
};
