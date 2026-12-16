#include "RTCMStationPosition.h"

#include <QtCore/QtEndian>

#include "GPSProtocolMath.h"
#include "RTCMFramer.h"

namespace {

constexpr quint16 ARP_MESSAGE = 1005;
constexpr quint16 ARP_WITH_HEIGHT_MESSAGE = 1006;
constexpr qsizetype ARP_PAYLOAD_SIZE = 19;
constexpr qsizetype HEIGHT_SIZE = 2;
constexpr double METERS_PER_UNIT = 0.0001;

double ecefMeters(const quint8* bytes)
{
    // Each signed 38-bit coordinate occupies the low 38 bits of five bytes, after two indicator bits.
    const qint64 raw = (qint64{bytes[0] & 0x3f} << 32) | qFromBigEndian<quint32>(bytes + 1);
    constexpr qint64 SIGN_BIT = qint64{1} << 37;
    return static_cast<double>((raw ^ SIGN_BIT) - SIGN_BIT) * METERS_PER_UNIT;
}

}  // namespace

std::optional<RTCMStationPosition> RTCMStationPosition::fromFrame(QByteArrayView frame)
{
    const auto id = RTCMFramer::frameMessageId(frame);
    if (id != ARP_MESSAGE && id != ARP_WITH_HEIGHT_MESSAGE) {
        return std::nullopt;
    }
    const qsizetype payloadSize = ARP_PAYLOAD_SIZE + (id == ARP_WITH_HEIGHT_MESSAGE ? HEIGHT_SIZE : 0);
    if (frame.size() != RTCMFramer::HEADER_SIZE + payloadSize + RTCMFramer::CRC_SIZE || !RTCMFramer::isValidFrame(frame)) {
        return std::nullopt;
    }

    const auto* payload = reinterpret_cast<const quint8*>(frame.data()) + RTCMFramer::HEADER_SIZE;
    const GPSProtocolMath::Ecef ecef{ecefMeters(payload + 4), ecefMeters(payload + 9), ecefMeters(payload + 14)};
    if (!GPSProtocolMath::nearEarthSurface(ecef)) {
        return std::nullopt;
    }
    RTCMStationPosition station;
    station.position = GPSProtocolMath::fromEcef(ecef);
    station.nonPhysical = (payload[4] & 0x40U) != 0;  // DF141 immediately precedes the 38-bit X coordinate.
    if (id == ARP_WITH_HEIGHT_MESSAGE) {
        station.antennaHeightMeters = qFromBigEndian<quint16>(payload + ARP_PAYLOAD_SIZE) * METERS_PER_UNIT;
    }
    return station;
}
