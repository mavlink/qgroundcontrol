#pragma once

#include <optional>

#include <QtPositioning/QGeoPositionInfo>

#include "GPSReceiverReports.h"

struct GPSEllipsoidPosition;
struct GPSNavigationValues;

enum class GPSAltitudeDatum
{
    Unknown = 0,
    MeanSeaLevel = 1,
    Ellipsoid = 2
};

/// Receiver-independent data. Unknown metadata remains absent, never a manufactured zero.
struct GPSObservation
{
    using FixQuality = GPSFixQuality;

    enum class PositionUse
    {
        GroundStation,
        Motion,
        RemoteID,
        Gga
    };

    QGeoPositionInfo position;
    quint64 monotonicTimestampUs = 0;
    quint64 sessionId = 0;
    FixQuality fixQuality = FixQuality::Unknown;
    // Coordinates can outlive a valid navigation solution.
    std::optional<bool> receiverFixValid = std::nullopt;

    GPSAltitudeDatum altitudeDatum = GPSAltitudeDatum::Unknown;
    std::optional<int> satellitesUsed;
    std::optional<double> horizontalDop;
    std::optional<double> altitudeEllipsoidMeters;
    /// Kept apart from QGeoPositionInfo::VerticalSpeed, whose sign Qt does not define.
    std::optional<double> velocityDownMetersPerSecond;
    /// The direction between a receiver's antennas in degrees from true north, if it is accurate enough to use. Kept apart
    /// from QGeoPositionInfo::Direction, the direction of travel.
    std::optional<double> antennaHeadingDegrees;

    /// Converts a native receiver solution that arrived at receivedAtUs on the monotonic clock.
    static GPSObservation fromNavigation(const GPSNavigationValues& navigation, quint64 receivedAtUs);
    /// A known antenna position, such as a fixed or surveyed RTK base, which receivers report as a time-only fix. Its
    /// height above mean sea level uses @a geoidSeparationMeters, the geoid's height above the ellipsoid, or else the
    /// geoid model's.
    static GPSObservation fromSurveyedPosition(const GPSEllipsoidPosition& position, double accuracyMeters, quint64 receivedAtUs,
                                               std::optional<double> geoidSeparationMeters = std::nullopt);
    /// Nominal accuracy in meters for receivers that report only DOP (DOP x 5.1 m UERE x 2).
    [[nodiscard]] static double accuracyFromDop(double dop);

    /// The owner separately enforces freshness and session authorization.
    [[nodiscard]] std::optional<GPSObservation> projected(PositionUse use) const;
    [[nodiscard]] bool hasNavigationSolution() const;
    /// Accurate enough to use, and measured: a static fix does not follow the receiver.
    [[nodiscard]] bool usable() const;
    [[nodiscard]] QGeoCoordinate coordinate() const;
    /// Converted with the geoid model, to about a meter, when only the height above the ellipsoid is known.
    [[nodiscard]] std::optional<double> altitudeMslMeters() const;
    /// Course over ground, or NaN when it is unknown or the receiver hardly moves.
    [[nodiscard]] double heading() const;
};
