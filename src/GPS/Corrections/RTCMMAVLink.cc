#include "RTCMMAVLink.h"

#include <cstring>
#include <memory>
#include <utility>

#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "MAVLinkLib.h"
#include "MAVLinkProtocol.h"
#include "QGCLoggingCategory.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialLink.h"
#endif

QGC_LOGGING_CATEGORY(RTCMMAVLinkLog, "GPS.Corrections.RTCMMavlink")
static_assert(RTCMMAVLinkPacket::kFragmentLen == MAVLINK_MSG_GPS_RTCM_DATA_FIELD_DATA_LEN);

namespace {

qint32 serialBaud([[maybe_unused]] const LinkConfiguration* config)
{
#ifndef QGC_NO_SERIAL_LINK
    const auto* const serial = qobject_cast<const SerialConfiguration*>(config);
    if (serial && !serial->usbDirect()) {
        return serial->baud();
    }
#endif
    return 0;
}

auto makeOutput(const std::shared_ptr<LinkInterface>& link)
{
    // Outputs hold the link weakly so they never extend its lifetime.
    return [weakLink = std::weak_ptr<LinkInterface>(link)](const GPSRTCMPacket& packet) {
        if (packet.data.size() > RTCMMAVLinkPacket::kFragmentLen) {
            qCWarning(RTCMMAVLinkLog) << "RTCM packet exceeds MAVLink payload limit";
            return false;
        }
        const auto target = weakLink.lock();
        if (!RTCMMAVLink::acceptsCorrections(target) || !target->mavlinkChannelIsSet()) {
            return false;
        }
        mavlink_gps_rtcm_data_t payload{};
        payload.flags = packet.flags;
        payload.len = static_cast<uint8_t>(packet.data.size());
        if (!packet.data.isEmpty()) {
            std::memcpy(payload.data, packet.data.constData(), packet.data.size());
        }
        mavlink_message_t message{};
        mavlink_msg_gps_rtcm_data_encode_chan(MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(), target->mavlinkChannel(), &message, &payload);
        target->sendMessageThreadSafe(message);
        return true;
    };
}

}  // namespace

RTCMMAVLink::RTCMMAVLink()
{
    qCDebug(RTCMMAVLinkLog) << this;
}

RTCMMAVLink::~RTCMMAVLink()
{
    qCDebug(RTCMMAVLinkLog) << this;
}

bool RTCMMAVLink::acceptsCorrections(const LinkConfiguration* config)
{
    return config && config->type() != LinkConfiguration::TypeLogReplay && !config->isHighLatency();
}

bool RTCMMAVLink::acceptsCorrections(const std::shared_ptr<LinkInterface>& link)
{
    return link && link->isConnected() && RTCMMAVLink::acceptsCorrections(link->linkConfiguration().get());
}

std::optional<RTCMMAVLink::Output> RTCMMAVLink::outputForLink(const std::shared_ptr<LinkInterface>& link)
{
    if (!acceptsCorrections(link)) {
        return std::nullopt;
    }
    const auto config = link->linkConfiguration();
    return Output{.send = makeOutput(link),
                  .linkName = config->name(),
                  .load = {.baud = serialBaud(config.get()), .bytesToWrite = link->bytesToWrite(), .radioFreeBuffer = link->radioFreeTransmitBuffer()},
                  .link = link.get()};
}

bool RTCMMAVLink::activeLinkShared() const
{
    return _vehicles == GPSCorrectionSettings::ActiveVehicle && _activeLinkShared && _activeLinkShared();
}

void RTCMMAVLink::setOutputProvider(OutputProvider provider, std::function<bool()> sharedLinkCheck)
{
    _outputProvider = std::move(provider);
    _activeLinkShared = std::move(sharedLinkCheck);
}

RTCMMAVLink::Submission RTCMMAVLink::submitToOutputs(QByteArrayView data, std::chrono::milliseconds now)
{
    Submission submitted;
    if (data.isEmpty()) {
        return submitted;
    }
    const auto packed = RTCMMAVLinkPacket::pack(data, _sequenceId);
    _sequenceId = packed.nextSequenceId;
    const auto destinations = outputs();
    if (!destinations.isEmpty()) {
        constexpr quint64 PACKET_OVERHEAD = MAVLINK_NUM_NON_PAYLOAD_BYTES + MAVLINK_MSG_ID_GPS_RTCM_DATA_LEN - MAVLINK_MSG_GPS_RTCM_DATA_FIELD_DATA_LEN;
        submitted.lineBytes = static_cast<quint64>(data.size()) + packed.packets.size() * PACKET_OVERHEAD;
    }
    _limiter.beginFrame(data);
    for (const auto& output : destinations) {
        if (!_limiter.admit(output.link, output.load, submitted.lineBytes, now)) {
            continue;
        }
        bool complete = true;
        for (const auto& packet : packed.packets) {
            if (!output.send || !output.send(packet)) {
                complete = false;
                break;
            }
            submitted.bytes += packet.data.size();
        }
        if (complete) {
            ++submitted.complete;
            submitted.vehicles.append(output.vehicles);
        } else {
            ++submitted.incomplete;
        }
    }
    _submittedBytes += submitted.bytes;
    return submitted;
}
