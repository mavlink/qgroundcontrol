#pragma once

#include <functional>

#include "MAVLinkMessageType.h"
#include "QGCStateMachine.h"

class MavCommandQueue;
class RequestMessageCoordinator;
class Vehicle;

/// The owner emits the signals and keeps both services alive. States subscribe only while waiting.
struct VehicleStateContext
{
    using CommandResult = std::function<void(quint32 vehicleId, int component, int command, int result, int failure)>;
    using MessageReceived = std::function<void(const mavlink_message_t&)>;

    QObject* owner = nullptr;
    MavCommandQueue* commands = nullptr;
    RequestMessageCoordinator* requests = nullptr;
    std::function<QMetaObject::Connection(QObject*, CommandResult)> onCommandResult;
    std::function<QMetaObject::Connection(QObject*, MessageReceived)> onMessageReceived;
};

/// \brief QGCStateMachine for a sequence that talks to a vehicle, which its states ask it for
///
class VehicleStateMachine : public QGCStateMachine
{
    Q_OBJECT
    Q_DISABLE_COPY(VehicleStateMachine)

public:
    /// @param scheduler As for QGCStateMachine
    VehicleStateMachine(const QString& machineName, Vehicle* vehicle, QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr);
    VehicleStateMachine(const QString& machineName, VehicleStateContext context, QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr);

    /// @return The vehicle, nullptr if the machine has none or the vehicle has been destroyed
    Vehicle* vehicle() const { return _vehicle; }
    const VehicleStateContext* context() const { return _context.owner ? &_context : nullptr; }

private:
    Vehicle* _vehicle = nullptr;
    VehicleStateContext _context;
};
