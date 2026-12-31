#pragma once

#include <cstdint>

#include <QtCore/QString>

#include "MAVLinkMessageType.h"

/// Message metadata and command names from the MAVLink dialect.
///
/// Use this instead of the dialect's inline mavlink_get_message_info*() helpers, which put a copy of the whole
/// metadata table into every translation unit that calls them.
namespace MAVLinkMessageInfo {

/// Returns nullptr if the dialect has no message with this id.
[[nodiscard]] const mavlink_message_info_t* byId(uint32_t msgId);

/// Returns the MAV_CMD name, or MAV_CMD(id) for an unknown command.
[[nodiscard]] QString commandName(uint16_t command);

struct CommandLabels
{
    QString raw;
    QString friendly;

    [[nodiscard]] QString displayName() const;
};

/// The application supplies translated mission labels. Standalone users get the dialect name.
using CommandLabelProvider = CommandLabels (*)(uint16_t command);
void setCommandLabelProvider(CommandLabelProvider provider);
[[nodiscard]] CommandLabels commandLabels(uint16_t command);

}  // namespace MAVLinkMessageInfo
