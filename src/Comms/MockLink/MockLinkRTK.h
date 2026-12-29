#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QByteArray>

#include "MAVLinkEnums.h"
#include "MAVLinkMessageType.h"
#include "QGCMutex.h"
#include "RTCMFramer.h"
#include "RTCMStreamContent.h"

/// \brief Simulates how a vehicle's GPS receiver uses RTK corrections (GPS_RTCM_DATA) for MockLink.
///
/// The fix becomes RTK float once the corrections have the base station's position and repeated observations, and RTK
/// fixed when that has lasted for TIME_TO_FIX. It falls back to 3D when the observations stop. As on a real vehicle, a
/// lost fragment loses its whole message.
///
/// Messages arrive on the main thread and the fix is read on the worker thread.
class MockLinkRTK
{
public:
    static constexpr std::chrono::milliseconds TIME_TO_FIX{2000};
    static constexpr std::chrono::milliseconds CORRECTION_TIMEOUT{10000};

    void handleMessage(const mavlink_message_t& message, qint64 nowMs);
    GPS_FIX_TYPE fixType(qint64 nowMs);

private:
    void _receive(QByteArrayView bytes, qint64 nowMs) QGC_REQUIRES(_mutex);
    bool _usable(qint64 nowMs) const QGC_REQUIRES(_mutex);

    QGCMutex _mutex;
    /// The fragments so far of the message being received; empty after a lost fragment.
    std::optional<QByteArray> _fragments QGC_GUARDED_BY(_mutex);
    uint8_t _sequence QGC_GUARDED_BY(_mutex) = 0;
    RTCMFrameDecoder _decoder QGC_GUARDED_BY(_mutex);
    RTCMStreamContent _content QGC_GUARDED_BY(_mutex);
    std::optional<qint64> _floatSinceMs QGC_GUARDED_BY(_mutex);
};
