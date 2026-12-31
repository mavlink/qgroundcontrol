#pragma once

#include <memory>

#include <QtCore/QtTypes>

#include "MAVLinkMessageType.h"

class FirmwarePluginInstanceData;
class LinkInterface;

/// Live vehicle state used when sending a command or retrying on a different link.
class MavCommandTransport
{
public:
    virtual ~MavCommandTransport() = default;

    virtual quint32 id() const = 0;
    virtual bool px4Firmware() const = 0;
    virtual FirmwarePluginInstanceData* firmwarePluginInstanceData() = 0;
    virtual std::shared_ptr<LinkInterface> primaryLink() const = 0;
    virtual bool sendMessageOnLinkThreadSafe(LinkInterface* link, mavlink_message_t message) = 0;
};
