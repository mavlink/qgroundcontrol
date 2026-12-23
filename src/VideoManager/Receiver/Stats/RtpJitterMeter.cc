#include "RtpJitterMeter.h"

#include <cstdlib>

namespace {

constexpr qint64 kRtpNsPerSecond = 1'000'000'000;

}  // namespace

void RtpJitterMeter::note(quint32 timestamp, qint64 arrivalNs)
{
    if (_clockRate <= 0) {
        return;
    }
    if (_lastArrivalNs) {
        // Timestamps wrap at 32 bits, and go back for a packet sent before the previous one.
        const qint64 sentApartNs = static_cast<qint64>(static_cast<qint32>(timestamp - _lastTimestamp)) * kRtpNsPerSecond / _clockRate;
        const qint64 deviationNs = std::abs((arrivalNs - *_lastArrivalNs) - sentApartNs);
        _jitterNs = (deviationNs + (15 * _jitterNs.value_or(0))) / 16;
    }
    _lastArrivalNs = arrivalNs;
    _lastTimestamp = timestamp;
}
