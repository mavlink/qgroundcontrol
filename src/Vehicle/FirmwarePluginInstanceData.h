#pragma once

#include <cstdint>

#include <QtCore/QMap>
#include <QtCore/QObject>

#include "MAVLinkEnums.h"

/// Per-vehicle command support and the base for firmware-specific vehicle state.
class FirmwarePluginInstanceData : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    enum class CommandSupportedResult : uint8_t
    {
        SUPPORTED = 23,
        UNSUPPORTED = 24,
        UNKNOWN = 25,
    };

    virtual CommandSupportedResult anyVersionSupportsCommand(MAV_CMD /*cmd*/) const { return CommandSupportedResult::UNKNOWN; }

    void setCommandSupported(MAV_CMD cmd, CommandSupportedResult status) { _commandSupport[cmd] = status; }

    CommandSupportedResult getCommandSupported(MAV_CMD cmd) const
    {
        // Only a negative answer applies to every version. Otherwise probe this vehicle until it replies.
        if (anyVersionSupportsCommand(cmd) == CommandSupportedResult::UNSUPPORTED) {
            return CommandSupportedResult::UNSUPPORTED;
        }
        return _commandSupport.value(cmd, CommandSupportedResult::UNKNOWN);
    }

private:
    QMap<MAV_CMD, CommandSupportedResult> _commandSupport;
};
