#include "GPSCorrectionLossAlert.h"

#include <algorithm>

void GPSCorrectionLossAlert::record(const QList<Vehicle>& recipients)
{
    _staleSinceMs.reset();
    // Only a complete frame changes a vehicle's last known dependence on this stream.
    for (const auto& vehicle : recipients) {
        if (_lost.remove(vehicle.id)) {
            _recovered.insert(vehicle.id);
        }
        if (vehicle.rtkFix) {
            _armed.insert(vehicle.id);
        } else {
            _armed.remove(vehicle.id);
        }
    }
}

GPSCorrectionLossAlert::Event GPSCorrectionLossAlert::update(Stream stream, const QSet<int>& selected, qint64 nowMs)
{
    _armed.intersect(selected);
    _lost.intersect(selected);
    const bool resumed = _lost.isEmpty() && _recovered.intersects(selected);
    _recovered.clear();
    if (stream == Stream::Fresh || _armed.isEmpty()) {
        _staleSinceMs.reset();
        return resumed && stream == Stream::Fresh ? Event::Resumed : Event::None;
    }
    if (!_staleSinceMs) {
        _staleSinceMs = nowMs;
    }
    if (nowMs - *_staleSinceMs < HOLD_OFF.count()) {
        return Event::None;
    }
    _lost.unite(_armed);
    _armed.clear();
    return Event::Lost;
}

QList<int> GPSCorrectionLossAlert::vehicles() const
{
    auto ids = _lost.values();
    std::ranges::sort(ids);
    return ids;
}
