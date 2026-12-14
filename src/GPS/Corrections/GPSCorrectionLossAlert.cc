#include "GPSCorrectionLossAlert.h"

#include <algorithm>

GPSCorrectionLossAlert::Event GPSCorrectionLossAlert::update(Stream stream, const QList<Vehicle>& vehicles, qint64 nowMs)
{
    _vehicles.removeIf([&vehicles](int id) { return std::ranges::find(vehicles, id, &Vehicle::id) == vehicles.end(); });
    if (stream == Stream::Receiving) {
        const bool resumed = _lost && armed();
        _lost = false;
        _staleSinceMs.reset();
        _vehicles.clear();
        for (const Vehicle& vehicle : vehicles) {
            if (vehicle.rtkFix) {
                _vehicles.append(vehicle.id);
            }
        }
        return resumed ? Event::Resumed : Event::None;
    }
    // A receiver may drop its RTK fix before the last frame expires. Keep the last set of RTK vehicles.
    if (stream == Stream::Fresh || _lost || !armed()) {
        return Event::None;
    }
    if (!_staleSinceMs) {
        _staleSinceMs = nowMs;
    }
    if (nowMs - *_staleSinceMs < HOLD_OFF.count()) {
        return Event::None;
    }
    _lost = true;
    std::ranges::sort(_vehicles);
    return Event::Lost;
}
