#include "GPSCorrectionLossAlert.h"

#include <algorithm>

void GPSCorrectionLossAlert::record(const QList<Vehicle>& recipients)
{
    _staleSinceMs.reset();
    // Only a complete frame changes a vehicle's last known dependence on this stream.
    for (const auto& vehicle : recipients) {
        if (_affected.contains(vehicle.id)) {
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
    _affected.intersect(selected);
    _recovered.intersect(selected);
    if (stream == Stream::Fresh) {
        _staleSinceMs.reset();
        if (!_affected.isEmpty() && _recovered == _affected) {
            _affected.clear();
            _recovered.clear();
            return Event::Resumed;
        }
        return Event::None;
    }
    _recovered.clear();
    if (_armed.isEmpty()) {
        _staleSinceMs.reset();
        return Event::None;
    }
    if (!_staleSinceMs) {
        _staleSinceMs = nowMs;
    }
    if (nowMs - *_staleSinceMs < HOLD_OFF.count()) {
        return Event::None;
    }
    _newlyLost = _armed.values();
    std::ranges::sort(_newlyLost);
    _affected.unite(_armed);
    _armed.clear();
    return Event::Lost;
}
