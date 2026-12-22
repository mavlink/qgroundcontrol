#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>

#include "MAVLinkLib.h"
#include "MAVLinkSigning.h"
#include "SigningChannel.h"

namespace SigningTestUtils {

inline QByteArrayView keyView(const MAVLinkSigning::SigningKey& key)
{
    return QByteArrayView(reinterpret_cast<const char*>(key.data()), key.size());
}

/// A HEARTBEAT encoded on @p channel, signed if the channel is signing
inline mavlink_message_t heartbeat(mavlink_channel_t channel, uint8_t sysid = 1)
{
    const mavlink_heartbeat_t payload{};
    mavlink_message_t message;
    (void) mavlink_msg_heartbeat_encode_chan(sysid, MAV_COMP_ID_AUTOPILOT1, channel, &message, &payload);
    return message;
}

/// A HEARTBEAT signed with @p key on @p channel, which is left unsigned again
inline mavlink_message_t signedHeartbeat(QByteArrayView key, mavlink_channel_t channel, uint8_t sysid = 1)
{
    SigningChannel signer;
    (void) signer.init(channel, key, MAVLinkSigning::insecureConnectionAcceptUnsignedCallback);
    const mavlink_message_t message = heartbeat(channel, sysid);
    (void) signer.init(channel, QByteArrayView(), nullptr);
    return message;
}

inline QByteArray wireBytes(const mavlink_message_t& message)
{
    uint8_t buffer[MAVLINK_MAX_PACKET_LEN];
    const uint16_t length = mavlink_msg_to_send_buffer(buffer, &message);
    return QByteArray(reinterpret_cast<const char*>(buffer), length);
}

/// Feeds @p bytes to the parser of @p channel and returns the framing result of the last byte
inline uint8_t parse(mavlink_channel_t channel, const QByteArray& bytes, mavlink_message_t* parsed = nullptr)
{
    mavlink_message_t message{};
    mavlink_status_t status{};
    uint8_t framing = MAVLINK_FRAMING_INCOMPLETE;
    for (const char byte : bytes) {
        framing = mavlink_parse_char(channel, static_cast<uint8_t>(byte), &message, &status);
    }
    if (parsed) {
        *parsed = message;
    }
    return framing;
}

}  // namespace SigningTestUtils
