#pragma once

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <variant>

#include <QtCore/QFlags>
#include <QtCore/QString>

#include "GPSType.h"

/// WGS84 geodetic position with ellipsoid height, not mean-sea-level altitude.
struct GPSEllipsoidPosition
{
    double latitudeDegrees = std::numeric_limits<double>::quiet_NaN();
    double longitudeDegrees = std::numeric_limits<double>::quiet_NaN();
    double altitudeMeters = std::numeric_limits<double>::quiet_NaN();

    bool operator==(const GPSEllipsoidPosition&) const = default;
};

/// Persisted bit indices match the baseCorrectionConstellations Fact. GPS is always requested.
enum class GPSCorrectionConstellation : uint8_t
{
    GLONASS = 1 << 0,
    Galileo = 1 << 1,
    BeiDou = 1 << 2,
    QZSS = 1 << 3,
};
Q_DECLARE_FLAGS(GPSCorrectionConstellations, GPSCorrectionConstellation)
Q_DECLARE_OPERATORS_FOR_FLAGS(GPSCorrectionConstellations)

inline constexpr GPSCorrectionConstellations GPS_ALL_CORRECTION_CONSTELLATIONS =
    GPSCorrectionConstellation::GLONASS | GPSCorrectionConstellation::Galileo | GPSCorrectionConstellation::BeiDou | GPSCorrectionConstellation::QZSS;

/// Configuration used only by the RTK base-station role.
struct GPSBaseStationConfig
{
    struct SurveyIn
    {
        double accuracyMeters = 0.0;
        std::chrono::seconds duration{0};
        bool operator==(const SurveyIn&) const = default;
    };

    struct Fixed
    {
        GPSEllipsoidPosition position{};
        float accuracyMeters = 0.0f;
        bool operator==(const Fixed&) const = default;
    };

    struct ReceiverAveraging
    {
        /// Maximum receiver-managed time, not a minimum duration or an accuracy guarantee.
        std::chrono::seconds maximumDuration{60};
        bool operator==(const ReceiverAveraging&) const = default;
    };

    using Mode = std::variant<SurveyIn, Fixed, ReceiverAveraging>;
    Mode mode = SurveyIn{};
    /// MSM4 instead of MSM7 observations: about a third less correction bandwidth, without Doppler.
    bool compactObservations = false;
    /// Output messages only. Receiver tracking remains unchanged.
    GPSCorrectionConstellations correctionConstellations = GPS_ALL_CORRECTION_CONSTELLATIONS;

    bool operator==(const GPSBaseStationConfig&) const = default;
};

/// A read-only receiver snapshot. No position from it is used for navigation or corrections.
struct GPSSurveyInspection
{
    QString identity;
    unsigned baudRate = 0;
    bool active = false;
    bool valid = false;
    /// Measurements are absent when RAM confirmed disabled time mode without a NAV-SVIN report.
    std::optional<std::chrono::seconds> duration;
    std::optional<double> meanAccuracyMeters;
    std::optional<GPSBaseStationConfig::SurveyIn> limits;
};

/// Applies to one u-blox base connection only. Continuing must never fall back to starting a survey.
enum class GPSSurveyAction
{
    Protect,
    Continue,
    Replace
};

/// A previous successful connection can change the search order, never the set of candidates or the evidence required.
struct GPSReceiverHint
{
    GPSType family = GPSType::automatic;
    unsigned baud = 0;
};

/// The receiver a saved base connection last configured. An automatic connection configures no other model.
struct GPSKnownReceiver
{
    /// Automatic accepts any receiver.
    GPSType family = GPSType::automatic;
    /// Model and firmware as the receiver reported them; empty when the family reports neither.
    QString identity;

    /// Whether @a model, empty when unknown, can be this receiver. Its firmware may have changed.
    [[nodiscard]] bool matchesModel(const QString& model) const { return identity.isEmpty() || model.isEmpty() || identity == model || identity.startsWith(model + u' '); }
};

/// One connection's receiver request. GPSType::passive receives the output the receiver already sends, unless
/// setUpPosition asks to turn it on first; every other type configures an RTK base.
struct GPSReceiverConfig
{
    GPSBaseStationConfig base{};
    /// Zero enables baud detection. Passive receivers are detected by listening only.
    uint32_t baudRate = 0;
    /// Per-connection consent to persistent receiver settings and the required restart.
    bool allowPersistentChanges = false;
    GPSSurveyAction surveyAction = GPSSurveyAction::Protect;
    GPSReceiverHint preferred{};
    GPSKnownReceiver expected{};
    /// Before listening, a passive session makes a u-blox receiver report its own position (GPSDriver::setUpPosition()).
    bool setUpPosition = false;
};

enum class GPSReceiverConfigError
{
    None,
    UnknownReceiver,
    InvalidSurveyIn,
    InvalidFixedBase,
    UnsupportedBaseMode,
    InvalidReceiverAveraging,
    InvalidBaudRate,
    UnsupportedPersistentConfiguration,
    UnsupportedSurveyAction,
    UnsupportedCompactObservations,
    UnsupportedCorrectionConstellations,
};

/// Zero requests automatic detection and is not an explicit rate.
[[nodiscard]] constexpr bool gpsValidExplicitBaudRate(uint32_t baudRate)
{
    return baudRate >= 1200 && baudRate <= 4000000;
}

/// Check the selected base mode against the existing receiver wire-unit limits.
[[nodiscard]] GPSReceiverConfigError gpsValidateBaseStationConfig(const GPSBaseStationConfig& config);

/// Precedence: recognized receiver, persistent permission, base mode, baud rate.
[[nodiscard]] GPSReceiverConfigError gpsValidateReceiverConfig(GPSType type, const GPSReceiverConfig& config);

/// Translated diagnostic; empty for GPSReceiverConfigError::None.
[[nodiscard]] QString gpsReceiverConfigErrorText(GPSReceiverConfigError error);
/// An empty diagnostic means the receiver supports the role and all supplied settings.
[[nodiscard]] QString gpsReceiverConfigError(GPSType type, const GPSReceiverConfig& config);

/// Tells the user that @a found answered where @a expected was the base.
[[nodiscard]] QString gpsDifferentReceiverText(const QString& found, const GPSKnownReceiver& expected);

/// Fits a GPSType::automatic request to the family detection found. Consent to persistent changes is a permission, so
/// it lapses where the family has no persistent configuration; a compact-observation request lapses where the family
/// has no compact option, which then sends its standard observations, and @a compactFallback, when given, reports that.
/// Receivers with a fixed set of observations use their standard set.
/// Any other option the family lacks is kept, for gpsDetectedReceiverConfigError() to report.
[[nodiscard]] GPSReceiverConfig gpsReceiverConfigForDetected(GPSType detected, GPSReceiverConfig config, bool* compactFallback = nullptr);

/// Why the @a detected family cannot perform @a config, naming the family and the option, such as "Detected
/// Septentrio receiver does not support receiver-managed averaging"; empty when it can.
[[nodiscard]] QString gpsDetectedReceiverConfigError(GPSType detected, const GPSReceiverConfig& config);
