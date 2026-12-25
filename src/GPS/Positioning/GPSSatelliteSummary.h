#pragma once

#include <optional>

#include <QtCore/QString>

struct GPSSatelliteReport;

/// The satellites a position source receives, which explain why it has no fix.
struct GPSSatelliteSummary
{
    static constexpr int SATELLITES_FOR_FIX = 4;
    /// A receiver needs about this signal, in dB-Hz, to decode a satellite's orbit.
    static constexpr int MINIMUM_SIGNAL = 25;

    std::optional<int> inView = std::nullopt;
    std::optional<int> used = std::nullopt;
    /// How many have at least MINIMUM_SIGNAL; unknown when the source reports no signals.
    std::optional<int> strong = std::nullopt;

    static GPSSatelliteSummary fromReport(const GPSSatelliteReport& report);

    /// Translated for display; empty when nothing is known.
    [[nodiscard]] QString text() const;

    bool operator==(const GPSSatelliteSummary&) const = default;
};
