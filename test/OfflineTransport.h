#pragma once

#include "MavCommandTransport.h"

class OfflineTransport final : public MavCommandTransport
{
public:
    quint32 id() const override { return 42; }
    bool px4Firmware() const override { return false; }
    FirmwarePluginInstanceData* firmwarePluginInstanceData() override { return nullptr; }
    std::shared_ptr<LinkInterface> primaryLink() const override { return {}; }
    bool sendMessageOnLinkThreadSafe(LinkInterface*, mavlink_message_t) override { return false; }
};
