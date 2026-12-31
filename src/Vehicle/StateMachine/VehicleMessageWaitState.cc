#include "VehicleMessageWaitState.h"

#include <utility>

#include "MavCommandQueue.h"
#include "VehicleStateMachine.h"

void VehicleMessageWaitState::setRequest(MessageEncoder encoder, int retryCount)
{
    _requestEncoder = std::move(encoder);
    _requestRetryCount = retryCount;
}

void VehicleMessageWaitState::connectWaitSignal()
{
    const auto* const context = contextOrWarn();
    if (!context || !context->onMessageReceived) {
        waitFailed();
        return;
    }

    _messageConnection = context->onMessageReceived(this, [this](const mavlink_message_t& message) { handleMessage(message); });
    if (!_messageConnection) {
        waitFailed();
    }
}

void VehicleMessageWaitState::disconnectWaitSignal()
{
    disconnect(_messageConnection);
}

void VehicleMessageWaitState::onWaitEntered()
{
    _requestRetriesDone = 0;
    _sendRequest();
}

void VehicleMessageWaitState::onWaitRestarted()
{
    _sendRequest();
}

void VehicleMessageWaitState::onWaitTimeout()
{
    if (_requestEncoder && (_requestRetriesDone < _requestRetryCount)) {
        _requestRetriesDone++;
        qCDebug(QGCStateMachineLog) << "Sending request again" << stateName() << "retry" << _requestRetriesDone;
        restartWait();
        return;
    }

    VehicleWaitState::onWaitTimeout();
}

void VehicleMessageWaitState::_sendRequest()
{
    // Without a vehicle the wait has failed when its signal was to be connected
    const auto* const context = vehicleContext();
    if (!_requestEncoder || waitEnded() || !context) {
        return;
    }

    const auto result = context->commands ? context->commands->sendMessage(_requestEncoder) : MavCommandQueue::SendResult::NoLink;
    if (result == MavCommandQueue::SendResult::NoLink) {
        qCWarning(QGCStateMachineLog) << "No active link available to send MAVLink message" << stateName();
        waitFailed();
    } else if (result == MavCommandQueue::SendResult::Failed) {
        qCWarning(QGCStateMachineLog) << "Failed to send MAVLink message" << stateName();
        waitFailed();
    }
}
