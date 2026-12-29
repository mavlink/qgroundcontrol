#include "RTCMLinkLimiter.h"

#include <algorithm>
#include <array>
#include <optional>

#include <QtCore/QtEndian>

#include "RTCMFramer.h"

namespace {

bool isObservation(uint16_t messageId)
{
    const bool legacy = (messageId >= 1001 && messageId <= 1004) || (messageId >= 1009 && messageId <= 1012);
    const bool msm = messageId >= 1071 && messageId <= 1137 && messageId % 10 >= 1 && messageId % 10 <= 7;
    return legacy || msm;
}

/// Position, antenna, receiver and GLONASS biases of the base station.
bool isStationDescription(uint16_t messageId)
{
    constexpr std::array<uint16_t, 6> MESSAGES{1005, 1006, 1007, 1008, 1033, 1230};
    return std::ranges::find(MESSAGES, messageId) != MESSAGES.end();
}

std::optional<uint32_t> epochTime(QByteArrayView frame, uint16_t messageId)
{
    // The time follows the 12-bit message number and station ID and takes up to 30 bits.
    constexpr qsizetype OFFSET = RTCMFramer::HEADER_SIZE + 3;
    if (!isObservation(messageId) || frame.size() < OFFSET + static_cast<qsizetype>(sizeof(quint32))) {
        return std::nullopt;
    }
    return qFromBigEndian<quint32>(frame.data() + OFFSET) >> 2;
}

}  // namespace

void RTCMLinkLimiter::beginFrame(QByteArrayView frame)
{
    const uint16_t messageId = RTCMFramer::frameMessageId(frame);
    _describesStation = isStationDescription(messageId);
    _epochStarts = false;
    if (const auto time = epochTime(frame, messageId)) {
        const auto known = _epochTimes.constFind(messageId);
        _epochStarts = known != _epochTimes.cend() && *known != *time;
        if (_epochStarts) {
            _epochTimes.clear();
        }
        _epochTimes.insert(messageId, *time);
    }
}

bool RTCMLinkLimiter::admit(const void* link, const Load& load, quint64 lineBytes, std::chrono::milliseconds now)
{
    Link& state = _links[link];
    const double lineRate = static_cast<double>(load.baud) / LINE_BITS_PER_BYTE;
    const Duration unsent = std::chrono::duration<double>(static_cast<double>(load.bytesToWrite) / (load.baud > 0 ? lineRate : ASSUMED_BYTES_PER_SECOND));
    const Duration estimated = (std::max) (Duration::zero(), state.busyUntil - now);
    const Duration queued = (std::max) (estimated, unsent);
    if (_epochStarts) {
        const bool behind = unsent > MAX_LEFTOVER || load.radioFreeBuffer.value_or(100) < MIN_RADIO_FREE_BUFFER;
        if (behind) {
            state.congestedEpochs = now - state.congestedAt <= CONGESTION_WINDOW ? state.congestedEpochs + 1 : 1;
            state.congestedAt = now;
        }
        state.epochAdmitted = !behind && queued <= MAX_LEFTOVER;
    }
    if ((!state.epochAdmitted && !_describesStation) || queued > MAX_QUEUED) {
        return false;
    }
    if (load.baud > 0) {
        state.busyUntil = now + estimated + std::chrono::duration<double>(static_cast<double>(lineBytes) / (lineRate * CAPACITY_PERCENT / 100));
    }
    return true;
}

bool RTCMLinkLimiter::congested(const void* link, std::chrono::milliseconds now) const
{
    const auto state = _links.constFind(link);
    return state != _links.cend() && state->congestedEpochs > 1 && now - state->congestedAt <= CONGESTION_WINDOW;
}
