#include <memory>
#include <utility>

#include <QtCore/QCoreApplication>

#include "MAVLinkLib.h"
#include "RetryableRequestMessageState.h"
#include "VehicleStateMachine.h"
#include "WaitForMavlinkMessageState.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    auto source = std::make_unique<RetryableRequestMessageState>(QStringLiteral("Source"), nullptr, MAVLINK_MSG_ID_HEARTBEAT);
    VehicleStateContext context;
    context.owner = source.get();
    context.onMessageReceived = [&source](QObject* receiver, VehicleStateContext::MessageReceived handler) {
        return QObject::connect(source.get(), &RetryableRequestMessageState::messageReceived, receiver, std::move(handler));
    };

    VehicleStateMachine machine(QStringLiteral("Heartbeat"), std::move(context));
    auto* const wait = new WaitForMavlinkMessageState(&machine, MAVLINK_MSG_ID_HEARTBEAT, 0);
    auto* const done = new QGCFinalState(&machine);
    wait->addTransition(wait, &QGCState::advance, done);
    machine.setInitialState(wait);
    machine.start();
    QCoreApplication::processEvents();
    if (!wait->active()) {
        return 1;
    }
    mavlink_message_t message{};
    message.msgid = MAVLINK_MSG_ID_HEARTBEAT;
    emit source->messageReceived(message);
    QCoreApplication::processEvents();
    if (machine.inProgress()) {
        return 2;
    }
    source.reset();
    return machine.context() ? 3 : 0;
}
