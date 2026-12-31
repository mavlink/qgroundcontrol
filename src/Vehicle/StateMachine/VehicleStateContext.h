#pragma once

#include <functional>

#include <QtCore/QObject>

#include "MAVLinkMessageType.h"

class MavCommandQueue;
class RequestMessageCoordinator;
class Vehicle;

/// The owner emits the signals and keeps both services alive. States subscribe only while waiting.
struct VehicleStateContext
{
    using CommandResult = std::function<void(quint32 vehicleId, int component, int command, int result, int failure)>;
    using MessageReceived = std::function<void(const mavlink_message_t&)>;

    QObject* owner = nullptr;
    Vehicle* vehicle = nullptr;
    MavCommandQueue* commands = nullptr;
    RequestMessageCoordinator* requests = nullptr;
    std::function<QMetaObject::Connection(QObject*, CommandResult)> onCommandResult;
    std::function<QMetaObject::Connection(QObject*, MessageReceived)> onMessageReceived;
};
