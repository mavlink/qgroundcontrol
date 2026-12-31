// The only translation unit that enables the dialect's message-info helpers. It skips the precompiled header and
// unity builds, which would include MAVLinkLib.h before this definition.
#define MAVLINK_USE_MESSAGE_INFO

#include "MAVLinkMessageInfo.h"

#include "MAVLinkEnums.h"
#include "MAVLinkLib.h"

namespace MAVLinkMessageInfo {

namespace {

CommandLabelProvider labelProvider = nullptr;

}  // namespace

const mavlink_message_info_t* byId(uint32_t msgId)
{
    return mavlink_get_message_info_by_id(msgId);
}

QString commandName(uint16_t command)
{
    const char* const name = qgc_mavlink_command_name(command);
    return name ? QString::fromLatin1(name) : QStringLiteral("MAV_CMD(%1)").arg(command);
}

QString CommandLabels::displayName() const
{
    return friendly.isEmpty() || friendly == raw ? raw : QStringLiteral("%1 (%2)").arg(friendly, raw);
}

void setCommandLabelProvider(CommandLabelProvider provider)
{
    labelProvider = provider;
}

CommandLabels commandLabels(uint16_t command)
{
    if (labelProvider) {
        return labelProvider(command);
    }
    const QString name = commandName(command);
    return {name, name};
}

}  // namespace MAVLinkMessageInfo
