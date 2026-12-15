#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QList>
#include <QtCore/QSet>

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
        Fresh,
        Stale,
    };

    enum class Event
    {
        None,
        Lost,
        Resumed,
    };

    /// Records each selected input frame, including frames no vehicle link admitted in full.
    void record(const QList<Vehicle>& recipients);
    [[nodiscard]] Event update(Stream stream, const QSet<int>& selected, qint64 nowMs);
    bool armed() const { return !_armed.isEmpty() || !_affected.isEmpty(); }
    /// Sorted recipients of the latest Lost event, excluding earlier unresolved interruptions.
    const QList<int>& newlyLostVehicles() const { return _newlyLost; }

    static constexpr std::chrono::milliseconds HOLD_OFF{10000};

private:
    QSet<int> _armed;
    // Vehicles with an outstanding warning and the subset served since the latest interruption.
    QSet<int> _affected;
    QSet<int> _recovered;
    QList<int> _newlyLost;
    std::optional<qint64> _staleSinceMs;
};
