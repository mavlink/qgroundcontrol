#include "RTCMMAVLink.h"

#include <cstring>
#include <memory>
#include <utility>

#include <QtCore/QHash>

#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "MAVLinkLib.h"
#include "MAVLinkProtocol.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialLink.h"
#endif

QGC_LOGGING_CATEGORY(RTCMMAVLinkLog, "GPS.Corrections.RTCMMavlink")
static_assert(RTCMMAVLinkPacket::kFragmentLen == MAVLINK_MSG_GPS_RTCM_DATA_FIELD_DATA_LEN);

namespace {

bool acceptsCorrections(const std::shared_ptr<LinkInterface>& link)
{
    return link && link->isConnected() && RTCMMAVLink::acceptsCorrections(link->linkConfiguration().get());
}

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
        if (!acceptsCorrections(target) || !target->mavlinkChannelIsSet()) {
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

QList<RTCMMAVLink::Output> correctionOutputs(GPSCorrectionSettings::CorrectionVehicles selection)
{
    QHash<const LinkInterface*, qsizetype> links;
    QList<RTCMMAVLink::Output> outputs;
    auto* manager = MultiVehicleManager::instance();
    if (!manager) {
        return {};
    }
    // Only a vehicle still on the live list can own an output, even during an active vehicle change.
    const Vehicle* const active = manager->activeVehicle();
    auto* vehicles = manager->vehicles();
    for (int index = 0; index < vehicles->count(); ++index) {
        auto* vehicle = vehicles->value<Vehicle*>(index);
        if (!vehicle || !vehicle->vehicleLinkManager() || (selection == GPSCorrectionSettings::ActiveVehicle && vehicle != active)) {
            continue;
        }
        const auto link = vehicle->vehicleLinkManager()->primaryLink().lock();
        if (!acceptsCorrections(link)) {
            continue;
        }
        const auto [entry, inserted] = links.tryEmplace(link.get(), outputs.size());
        if (inserted) {
            const auto config = link->linkConfiguration();
            outputs.append({.send = makeOutput(link),
                            .linkName = config->name(),
                            .load = {.baud = serialBaud(config.get()), .bytesToWrite = link->bytesToWrite(), .radioFreeBuffer = link->radioFreeTransmitBuffer()},
                            .link = link.get()});
        }
        auto* gps = vehicle->gpsFactGroup();
        const int fix = gps && gps->telemetryAvailable() ? gps->lock()->rawValue().toInt() : GPS_FIX_TYPE_NO_GPS;
        outputs[entry.value()].vehicles.append({.id = static_cast<int>(vehicle->id()), .rtkFix = fix == GPS_FIX_TYPE_RTK_FLOAT || fix == GPS_FIX_TYPE_RTK_FIXED});
    }
    return outputs;
}

}  // namespace

RTCMMAVLink::RTCMMAVLink()
    : _outputProvider([this]() { return correctionOutputs(_vehicles); })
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

bool RTCMMAVLink::activeLinkShared() const
{
    if (_vehicles != GPSCorrectionSettings::ActiveVehicle) {
        return false;
    }
    auto* manager = MultiVehicleManager::instance();
    auto* active = manager ? manager->activeVehicle() : nullptr;
    if (!active || !manager->vehicles()->contains(active) || !active->vehicleLinkManager()) {
        return false;
    }
    const auto link = active->vehicleLinkManager()->primaryLink().lock();
    if (!::acceptsCorrections(link)) {
        return false;
    }
    // A vehicle can hear the broadcast even when it uses this link only as a backup.
    auto* vehicles = manager->vehicles();
    for (int index = 0; index < vehicles->count(); ++index) {
        auto* other = vehicles->value<Vehicle*>(index);
        if (other && other != active && other->vehicleLinkManager() && other->vehicleLinkManager()->containsLink(link.get())) {
            return true;
        }
    }
    return false;
}

void RTCMMAVLink::setOutputProvider(OutputProvider provider)
{
    _outputProvider = std::move(provider);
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
