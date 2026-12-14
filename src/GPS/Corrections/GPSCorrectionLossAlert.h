#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QList>

/// Tracks correction interruptions for selected vehicles that reported RTK while frames were arriving.
class GPSCorrectionLossAlert
{
public:
    struct Vehicle
    {
        int id = 0;
        bool rtkFix = false;

        bool operator==(const Vehicle&) const = default;
    };

    enum class Stream
    {
        Receiving,
        Fresh,  ///< No new frames this tick, but the last one is still fresh.
        Stale,
    };

    enum class Event
    {
        None,
        Lost,
        Resumed,
    };

    [[nodiscard]] Event update(Stream stream, const QList<Vehicle>& vehicles, qint64 nowMs);
    bool armed() const { return !_vehicles.isEmpty(); }
    const QList<int>& vehicles() const { return _vehicles; }

    static constexpr std::chrono::milliseconds HOLD_OFF{10000};

private:
    QList<int> _vehicles;
    std::optional<qint64> _staleSinceMs;
    bool _lost = false;
};
