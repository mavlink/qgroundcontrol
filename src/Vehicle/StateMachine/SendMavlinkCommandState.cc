#include "SendMavlinkCommandState.h"

#include <functional>

#include "MAVLinkMessageInfo.h"
#include "MavCommandQueue.h"
#include "VehicleStateMachine.h"

SendMavlinkCommandState::SendMavlinkCommandState(QState* parent, MAV_CMD command, double param1, double param2, double param3, double param4, double param5, double param6,
                                                 double param7)
    : VehicleWaitState(QStringLiteral("SendMavlinkCommandState"), parent, 0)
{
    setup(command, param1, param2, param3, param4, param5, param6, param7);
}

SendMavlinkCommandState::SendMavlinkCommandState(QState* parent)
    : VehicleWaitState(QStringLiteral("SendMavlinkCommandState"), parent, 0)
{}

void SendMavlinkCommandState::setup(MAV_CMD command, double param1, double param2, double param3, double param4, double param5, double param6, double param7)
{
    _command = command;
    _param1 = param1;
    _param2 = param2;
    _param3 = param3;
    _param4 = param4;
    _param5 = param5;
    _param6 = param6;
    _param7 = param7;
    _configured = true;
}

void SendMavlinkCommandState::connectWaitSignal()
{
    // onWaitEntered reports a missing vehicle
    if (const auto* context = vehicleContext(); context && context->onCommandResult) {
        _resultConnection = context->onCommandResult(this, std::bind_front(&SendMavlinkCommandState::_mavCommandResult, this));
    }
}

void SendMavlinkCommandState::disconnectWaitSignal()
{
    disconnect(_resultConnection);
}

void SendMavlinkCommandState::onWaitEntered()
{
    if (!_configured) {
        qCCritical(QGCStateMachineLog) << "SendMavlinkCommandState not configured";
        waitFailed();
        return;
    }

    const auto* const context = contextOrWarn();
    if (!context || !context->commands || !_resultConnection) {
        waitFailed();
        return;
    }

    qCDebug(QGCStateMachineLog) << QStringLiteral("Sending %1 command").arg(MAVLinkMessageInfo::commandLabels(_command).friendly);

    // Vehicle refuses a command that is pending already before this call returns
    _sendingCommand = true;
    context->commands->sendCommand(_targetComponent, _command, false /* showError */, static_cast<float>(_param1), static_cast<float>(_param2), static_cast<float>(_param3),
                                   static_cast<float>(_param4), static_cast<float>(_param5), static_cast<float>(_param6), static_cast<float>(_param7));
    _sendingCommand = false;
}

void SendMavlinkCommandState::_mavCommandResult(quint32 vehicleId, int targetComponent, int command, int ackResult, int failureCode)
{
    Q_UNUSED(vehicleId);

    const auto* const context = vehicleContext();
    if (!context || sender() != context->owner) {
        return;
    }
    if ((command != _command) || (targetComponent != _targetComponent)) {
        return;  // Not our command, or the same command sent to another component
    }

    const QString commandName = MAVLinkMessageInfo::commandLabels(_command).friendly;

    if (failureCode == VehicleTypes::MavCmdResultFailureNoResponseToCommand) {
        qCDebug(QGCStateMachineLog) << QStringLiteral("%1 Command - No response from vehicle").arg(commandName);
        waitFailed();
    } else if (failureCode == VehicleTypes::MavCmdResultFailureDuplicateCommand) {
        if (!_sendingCommand) {
            // Refused is the same command that something else sent while this one waits for its result
            return;
        }
        qCWarning(QGCStateMachineLog) << QStringLiteral("%1 Command - Duplicate command pending").arg(commandName);
        waitFailed();
    } else if (ackResult != MAV_RESULT_ACCEPTED) {
        qCWarning(QGCStateMachineLog) << QStringLiteral("%1 Command failed = ack.result: %2").arg(commandName).arg(ackResult);
        waitFailed();
    } else {
        // MAV_RESULT_ACCEPTED
        qCDebug(QGCStateMachineLog) << QStringLiteral("%1 Command succeeded").arg(commandName);
        waitComplete();
    }
}
