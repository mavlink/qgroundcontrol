#pragma once

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>

#include "GPSReceiverConfig.h"
#include "MonotonicClock.h"

namespace GPSFixQualities {

Q_NAMESPACE

enum class GPSFixQuality
{
    Unknown = 0,
    NoFix = 1,
    Fix2D = 2,
    Fix3D = 3,
    Differential = 4,
    RTKFloat = 5,
    RTKFixed = 6,
    /// The receiver holds a surveyed or entered position, as a base does, instead of measuring one.
    Static = 7,
    Extrapolated = 8,
};
Q_ENUM_NS(GPSFixQuality)

}  // namespace GPSFixQualities

using GPSFixQuality = GPSFixQualities::GPSFixQuality;

[[nodiscard]] constexpr GPSFixQuality gpsFixQualityFromValue(int value)
{
    return value >= static_cast<int>(GPSFixQuality::Unknown) && value <= static_cast<int>(GPSFixQuality::Extrapolated) ? static_cast<GPSFixQuality>(value) : GPSFixQuality::Unknown;
}

namespace GPSConstellations {

Q_NAMESPACE

enum class GPSConstellation
{
    Unknown,
    GPS,
    GLONASS,
    Galileo,
    BeiDou,
    QZSS,
    SBAS,
    NavIC
};
Q_ENUM_NS(GPSConstellation)

}  // namespace GPSConstellations

using GPSConstellation = GPSConstellations::GPSConstellation;

/// Translated for display.
[[nodiscard]] QString gpsConstellationName(GPSConstellation constellation);

struct GPSIntegrityReport
{
    enum class JammingState
    {
        Unknown,
        Ok,
        Warning,
        Critical
    };
    enum class SpoofingState
    {
        Unknown,
        None,
        Indicated,
        Multiple
    };
    /// Ordered by severity, so the worst of several reports is the greatest.
    enum class AntennaState
    {
        Unknown,
        Ok,
        Open,
        Short
    };

    [[nodiscard]] static constexpr JammingState jammingStateFromValue(int value)
    {
        return value >= static_cast<int>(JammingState::Unknown) && value <= static_cast<int>(JammingState::Critical) ? static_cast<JammingState>(value) : JammingState::Unknown;
    }

    [[nodiscard]] static constexpr SpoofingState spoofingStateFromValue(int value)
    {
        return value >= static_cast<int>(SpoofingState::Unknown) && value <= static_cast<int>(SpoofingState::Multiple) ? static_cast<SpoofingState>(value) : SpoofingState::Unknown;
    }

    struct Jamming
    {
        uint64_t timestampUs = 0;
        JammingState state = JammingState::Unknown;
    };

    struct Spoofing
    {
        uint64_t timestampUs = 0;
        SpoofingState state = SpoofingState::Unknown;
    };

    struct Antenna
    {
        uint64_t timestampUs = 0;
        AntennaState state = AntennaState::Unknown;
    };

    // Receipt of this update; the retained diagnostic groups have independent receipts.
    uint64_t timestampUs = 0;
    Jamming jamming{};
    Spoofing spoofing{};
    Antenna antenna{};
    /// Receipt of the latest report that the receiver dropped output its connection could not carry; zero when none.
    /// Consumers decide how long it stays relevant.
    uint64_t outputOverflowUs = 0;

    /// Receipt age at which a diagnostic group reverts to unknown.
    static constexpr std::chrono::microseconds DIAGNOSTIC_MAX_AGE = std::chrono::seconds(5);

    /// Project independent diagnostic groups at the consumer's monotonic time.
    GPSIntegrityReport freshAt(uint64_t nowUs, std::chrono::microseconds maximumAge = DIAGNOSTIC_MAX_AGE) const
    {
        auto result = *this;
        if (!MonotonicClock::fresh(jamming.timestampUs, nowUs, maximumAge)) {
            result.jamming.state = JammingState::Unknown;
        }
        if (!MonotonicClock::fresh(spoofing.timestampUs, nowUs, maximumAge)) {
            result.spoofing.state = SpoofingState::Unknown;
        }
        if (!MonotonicClock::fresh(antenna.timestampUs, nowUs, maximumAge)) {
            result.antenna.state = AntennaState::Unknown;
        }
        return result;
    }
};

/// How old the corrections in a solution are, as a range because u-blox receivers report only that.
struct GPSCorrectionAge
{
    double minimumSeconds = 0;
    /// Equal to the minimum for an exact age, infinite for a range without an upper end.
    double maximumSeconds = 0;

    [[nodiscard]] static constexpr GPSCorrectionAge exactly(double seconds) { return {seconds, seconds}; }

    bool operator==(const GPSCorrectionAge&) const = default;
};

struct GPSNavigationValues
{
    using FixType = GPSFixQuality;

    uint64_t timestampUs = 0;
    uint64_t utcTimeUs = 0;
    FixType fixType = FixType::Unknown;
    double latitudeDegrees = std::numeric_limits<double>::quiet_NaN();
    double longitudeDegrees = std::numeric_limits<double>::quiet_NaN();
    double altitudeMslMeters = std::numeric_limits<double>::quiet_NaN();
    double altitudeEllipsoidMeters = std::numeric_limits<double>::quiet_NaN();
    float horizontalAccuracyMeters = std::numeric_limits<float>::quiet_NaN();
    float verticalAccuracyMeters = std::numeric_limits<float>::quiet_NaN();
    float horizontalDop = std::numeric_limits<float>::quiet_NaN();
    float verticalDop = std::numeric_limits<float>::quiet_NaN();
    // Unavailable when the producer rejects its velocity solution, even with a valid position fix.
    float speedMetersPerSecond = std::numeric_limits<float>::quiet_NaN();
    float courseRadians = std::numeric_limits<float>::quiet_NaN();
    float courseAccuracyRadians = std::numeric_limits<float>::quiet_NaN();
    float velocityDownMetersPerSecond = std::numeric_limits<float>::quiet_NaN();
    /// GPSHeadingReport's heading while it is fresh. Unlike the course it is known without movement.
    double headingDegrees = std::numeric_limits<double>::quiet_NaN();
    double headingAccuracyDegrees = std::numeric_limits<double>::quiet_NaN();
    std::optional<uint8_t> satellitesUsed = std::nullopt;
    /// Empty when the receiver reports no corrections, or does not report their age.
    std::optional<GPSCorrectionAge> correctionAge = std::nullopt;
};

/// The direction between the antennas of a dual-antenna receiver, clockwise from true north.
struct GPSHeadingReport
{
    /// Heading and position sentences arrive separately, so a heading outlives a late or lost one.
    static constexpr std::chrono::milliseconds FRESHNESS_TIMEOUT{2000};

    uint64_t timestampUs = 0;
    /// NaN when the receiver reports that it has no heading.
    double degrees = std::numeric_limits<double>::quiet_NaN();
    double accuracyDegrees = std::numeric_limits<double>::quiet_NaN();
};

struct GPSPositionReport
{
    using FixType = GPSNavigationValues::FixType;

    static constexpr std::chrono::milliseconds FRESHNESS_TIMEOUT{5000};

    GPSNavigationValues navigation{};
    GPSIntegrityReport integrity{};
};

struct GPSSatellite
{
    Q_GADGET

    // clang-format off
    Q_PROPERTY(GPSConstellation constellation     MEMBER constellation     CONSTANT FINAL)
    Q_PROPERTY(QString          constellationName READ   constellationName CONSTANT FINAL)
    Q_PROPERTY(quint16          satelliteId       MEMBER id                CONSTANT FINAL)
    Q_PROPERTY(quint16          azimuthDegrees    MEMBER azimuthDegrees    CONSTANT FINAL)
    Q_PROPERTY(qint8            elevationDegrees  MEMBER elevationDegrees  CONSTANT FINAL)
    Q_PROPERTY(bool             directionKnown    MEMBER directionKnown    CONSTANT FINAL)
    Q_PROPERTY(quint8           signalDbHz        MEMBER signalDbHz        CONSTANT FINAL)
    Q_PROPERTY(bool             used              READ   used              CONSTANT FINAL)
    Q_PROPERTY(bool             useKnown          READ   useKnown          CONSTANT FINAL)
    // clang-format on

public:
    static constexpr int MAX_ID = 999;  ///< Three-digit NMEA identifiers also bound the number of distinct satellites in one system.

    enum class Use : uint8_t
    {
        Unknown,
        Unused,
        Used,
    };

    GPSConstellation constellation = GPSConstellation::Unknown;
    uint16_t id = 0;  ///< Constellation-local number or SBAS PRN.
    uint16_t azimuthDegrees = 0;
    int8_t elevationDegrees = 0;
    bool directionKnown = false;
    uint8_t signalDbHz = 0;  ///< Strongest reported C/N0, zero if unavailable.
    Use use = Use::Unknown;

    QString constellationName() const { return gpsConstellationName(constellation); }
    bool used() const { return use == Use::Used; }
    bool useKnown() const { return use != Use::Unknown; }

    void setDirection(int elevation, int azimuth)
    {
        // Some receivers encode unknown elevation as -91 and north as 360.
        directionKnown = elevation >= -90 && elevation <= 90 && azimuth >= 0 && azimuth <= 360;
        if (directionKnown) {
            elevationDegrees = static_cast<int8_t>(elevation);
            azimuthDegrees = static_cast<uint16_t>(azimuth % 360);
        }
    }

    bool operator==(const GPSSatellite&) const = default;
};

/// A decoded constellation. NMEA can report the satellites in use independently of its view.
struct GPSSatelliteSystem
{
    GPSConstellation constellation = GPSConstellation::Unknown;
    uint64_t inViewTimestampUs = 0;
    int inView = 0;
    uint64_t inUseTimestampUs = 0;
    std::optional<int> inUse = std::nullopt;
    QList<GPSSatellite> satellites;
    QList<int> usedIds;     ///< GSA membership when supplied separately from the signal data.
    bool combined = false;  ///< Unscoped NMEA GN data expires independently of constellation-specific reports.
};

struct GPSConstellationCount
{
    Q_GADGET

    // clang-format off
    Q_PROPERTY(GPSConstellation constellation     MEMBER constellation     CONSTANT FINAL)
    Q_PROPERTY(QString          constellationName READ   constellationName CONSTANT FINAL)
    Q_PROPERTY(int              inView            MEMBER inView            CONSTANT FINAL)
    Q_PROPERTY(int              used              READ   usedCount         CONSTANT FINAL)
    // clang-format on

public:
    GPSConstellation constellation = GPSConstellation::Unknown;
    int inView = 0;
    std::optional<int> used = std::nullopt;

    QString constellationName() const { return gpsConstellationName(constellation); }
    int usedCount() const { return used.value_or(-1); }

    bool operator==(const GPSConstellationCount&) const = default;
};

struct GPSSatelliteReport
{
    struct PositionUsage
    {
        uint64_t positionTimestampUs;
        int satellitesUsed;

        bool operator==(const PositionUsage&) const = default;
    };

    // Latest accepted view receipt. Zero plus absent inView means no view coverage.
    uint64_t timestampUs = 0;
    std::optional<int> inView = std::nullopt;
    std::optional<int> used = std::nullopt;

    /// Sorted by constellation, then satellite number. Preserve all observations for display filters.
    QList<GPSConstellationCount> constellations{};
    QList<GPSSatellite> satellites{};

    /// A late count for one published fix. The sky view can have a different count and receipt time.
    std::optional<PositionUsage> positionUsage = std::nullopt;

    bool operator==(const GPSSatelliteReport&) const = default;
};

/// Difference between the RTCM antenna reference point and the configured antenna.
struct GPSFixedBaseOffset
{
    double distanceMeters = 0.;
    double horizontalMeters = 0.;
    double verticalMeters = 0.;  ///< Reported minus configured ellipsoid height.
};

/// An advisory comparison made before the receiver starts holding its configured position.
struct GPSFixedBaseCheck
{
    enum class Result : uint8_t
    {
        Waiting,
        Unchecked,
        Plausible,
        Implausible,
    };

    // Allow for the first uncorrected fix after startup. This check catches gross site errors.
    static constexpr double PLAUSIBLE_DISTANCE_METERS = 50;
    static constexpr std::chrono::seconds WAIT{30};

    Result result = Result::Waiting;
    double distanceMeters = std::numeric_limits<double>::quiet_NaN();
    /// Estimated accuracy of the measured position in three dimensions, like the distance; NaN when not reported.
    double measuredAccuracyMeters = std::numeric_limits<double>::quiet_NaN();
};

struct GPSSurveyReport
{
    /// Receipt of this status; a status a family buffered keeps its original receipt.
    uint64_t timestampUs = 0;
    GPSEllipsoidPosition position{};
    std::optional<double> meanAccuracyMeters = std::nullopt;
    std::chrono::seconds duration{0};
    bool valid = false;
    bool active = false;

    std::optional<GPSFixedBaseCheck> fixedCheck = std::nullopt;

    /// An active survey can still carry the previous result's valid flag.
    bool isComplete() const { return valid && !active; }
};
