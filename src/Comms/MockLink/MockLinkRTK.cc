#include "MockLinkRTK.h"

#include <algorithm>

#include "MAVLinkLib.h"

void MockLinkRTK::handleMessage(const mavlink_message_t& message, qint64 nowMs)
{
    mavlink_gps_rtcm_data_t packet{};
    mavlink_msg_gps_rtcm_data_decode(&message, &packet);
    const QByteArrayView data(packet.data, (std::min) (packet.len, static_cast<uint8_t>(sizeof(packet.data))));
    const bool fragmented = packet.flags & 0x1;
    const int fragment = (packet.flags >> 1) & 0x3;
    const uint8_t sequence = packet.flags >> 3;

    const QGCMutexLocker locker(_mutex);
    if (!fragmented) {
        _receive(data, nowMs);
        return;
    }
    constexpr qsizetype FRAGMENT_SIZE = sizeof(packet.data);
    if (fragment == 0) {
        _fragments.emplace();
        _sequence = sequence;
    }
    if (!_fragments || sequence != _sequence || _fragments->size() != fragment * FRAGMENT_SIZE) {
        _fragments.reset();
        return;
    }
    _fragments->append(data);
    if (data.size() < FRAGMENT_SIZE || fragment == 3) {
        _receive(*_fragments, nowMs);
        _fragments.reset();
    }
}

GPS_FIX_TYPE MockLinkRTK::fixType(qint64 nowMs)
{
    const QGCMutexLocker locker(_mutex);
    if (!_usable(nowMs)) {
        _floatSinceMs.reset();
        return GPS_FIX_TYPE_3D_FIX;
    }
    if (!_floatSinceMs) {
        _floatSinceMs = nowMs;
    }
    return nowMs - *_floatSinceMs < TIME_TO_FIX.count() ? GPS_FIX_TYPE_RTK_FLOAT : GPS_FIX_TYPE_RTK_FIXED;
}

void MockLinkRTK::_receive(QByteArrayView bytes, qint64 nowMs)
{
    for (const char byte : bytes) {
        for (auto frame = _decoder.addByte(static_cast<uint8_t>(byte), nowMs); frame; frame = _decoder.nextFrame()) {
            if (frame->valid) {
                _content.record(frame->data, frame->receivedAtMs);
            }
        }
    }
}

bool MockLinkRTK::_usable(qint64 nowMs) const
{
    if (!_content.station() || nowMs - _content.positionAtMs() >= RTCMStreamContent::POSITION_TIMEOUT.count()) {
        return false;
    }
    const auto systems = _content.observed(nowMs);
    for (const auto& system : systems) {
        if (_content.repeatedObservations(system.constellation, nowMs, CORRECTION_TIMEOUT)) {
            return true;
        }
    }
    return false;
}
