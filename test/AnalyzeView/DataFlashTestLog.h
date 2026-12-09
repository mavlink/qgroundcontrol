#pragma once

#include <cstdint>
#include <cstring>

#include <QtCore/QByteArray>
#include <QtCore/QtGlobal>
#include <QtPositioning/QGeoCoordinate>

/// Builders of ArduPilot DataFlash log bytes for the tests that parse one
namespace DataFlashTestLog {

inline constexpr uint8_t kFmtType = 128;
inline constexpr uint8_t kGpsType = 153;
inline constexpr uint8_t kFmtuType = 177;

inline void appendBinMessage(QByteArray& bytes, uint8_t type, const QByteArray& payload)
{
    bytes.append(static_cast<char>(0xA3));
    bytes.append(static_cast<char>(0x95));
    bytes.append(static_cast<char>(type));
    bytes.append(payload);
}

/// Payload of the FMT message that declares a message type. \a length is that of a whole message, with its
/// 3 byte header.
inline QByteArray makeFmtPayloadStr(uint8_t type, uint8_t length, const char* name, const char* format,
                                    const char* columns)
{
    QByteArray payload(86, '\0');
    payload[0] = static_cast<char>(type);
    payload[1] = static_cast<char>(length);
    // Fixed-width fields: name 4 bytes, format 16, columns 64
    memcpy(payload.data() + 2, name, qMin<size_t>(4, strlen(name)));
    memcpy(payload.data() + 6, format, qMin<size_t>(16, strlen(format)));
    memcpy(payload.data() + 22, columns, qMin<size_t>(64, strlen(columns)));
    return payload;
}

/// Declares the GPS message of appendGps, with the units and multipliers that scale its altitude to meters
inline void appendGpsFormat(QByteArray& bytes)
{
    // GPS: Q(TimeUS) + B(I) + B(Status) + L(Lat) + L(Lng) + e(Alt) = 22 byte payload
    appendBinMessage(bytes, kFmtType, makeFmtPayloadStr(kGpsType, 25, "GPS", "QBBLLe", "TimeUS,I,Status,Lat,Lng,Alt"));
    appendBinMessage(bytes, kFmtType,
                     makeFmtPayloadStr(kFmtuType, 44, "FMTU", "QBNN", "TimeUS,FmtType,UnitIds,MultIds"));

    QByteArray units(41, '\0');
    units[8] = static_cast<char>(kGpsType);
    memcpy(units.data() + 9, "s#-DUm", 6);
    memcpy(units.data() + 25, "F--GGB", 6);
    appendBinMessage(bytes, kFmtuType, units);
}

/// A GPS message at \a coordinate with its altitude. \a status 3 is a 3D fix.
inline void appendGps(QByteArray& bytes, uint64_t timeUs, uint8_t instance, uint8_t status,
                      const QGeoCoordinate& coordinate)
{
    QByteArray payload(22, '\0');
    const int32_t latRaw = qRound(coordinate.latitude() * 1.0e7);
    const int32_t lonRaw = qRound(coordinate.longitude() * 1.0e7);
    const int32_t altRaw = qRound(coordinate.altitude() * 100.0);
    memcpy(payload.data(), &timeUs, 8);
    payload[8] = static_cast<char>(instance);
    payload[9] = static_cast<char>(status);
    memcpy(payload.data() + 10, &latRaw, 4);
    memcpy(payload.data() + 14, &lonRaw, 4);
    memcpy(payload.data() + 18, &altRaw, 4);
    appendBinMessage(bytes, kGpsType, payload);
}

}  // namespace DataFlashTestLog
