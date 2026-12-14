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
    bool armed() const { return !_armed.isEmpty() || !_lost.isEmpty() || !_recovered.isEmpty(); }
    QList<int> vehicles() const;

    static constexpr std::chrono::milliseconds HOLD_OFF{10000};

private:
    QSet<int> _armed;
    QSet<int> _lost;
    QSet<int> _recovered;
    std::optional<qint64> _staleSinceMs;
};
