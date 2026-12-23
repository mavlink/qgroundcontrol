#pragma once

#include <optional>

#include <QtCore/QString>

#include "GPSConnectionErrors.h"
#include "GPSReceiverConnectionPolicy.h"
#include "GPSReceiverReports.h"
#include "GPSType.h"
#include "RTKSettings.h"

/// The wording of GPSReceiver's errors, warnings and labels, translated in the GPSReceiver context.
namespace GPSReceiverMessages {

struct Failure
{
    /// Safe for the clipboard report. The message may include private transport details.
    QString category;
    QString guidance;
    QString message;
};

/// The error a session leaves when it ends with @a error and the transport's or protocol's @a detail, after the
/// connection policy chose @a outcome.
[[nodiscard]] Failure sessionEnded(GPSReceiverSessionOutcome outcome, GPSConnectionError error, const QString& detail, bool portRemoved);

/// The error of an automatic connection that the @a family receiver refused for lack of flash-save consent.
[[nodiscard]] QString consentRefused(const QString& detail, GPSType family);

/// Why a passive receiver delivers no position, for the protocol @a detected in its output; empty when positions
/// arrive, or when forwarding is all a corrections-only receiver needs to do.
[[nodiscard]] QString inputProblem(GPSInputProblem problem, std::optional<GPSType> detected, const QString& endpoint, bool forwardingCorrections, bool positionOnly);

/// An output overflow does not identify which messages were dropped.
[[nodiscard]] QString outputOverflow(bool correctionsEnabled, bool compactObservations);

/// The age of the corrections in the receiver's solution, such as "1.2 s", "1–2 s" or "over 120 s".
[[nodiscard]] QString correctionAge(const GPSCorrectionAge& age);

/// The short label of a fix type; empty for an unknown one.
[[nodiscard]] QString fixLabel(GPSFixQuality fixType);

enum class SurveyState
{
    Inactive,
    Active,
    Observing,
    AwaitingAccuracy,
    AboveLimit,
    Overdue,
    Confirming,
};

/// Allow for rounding in receiver configuration commands and the RTCM reference point.
inline constexpr double RTCM_POSITION_TOLERANCE_METERS = 0.1;

/// The toolbar and receiver status must agree even at the 10 cm boundary.
[[nodiscard]] bool rtcmPositionMismatch(const std::optional<GPSFixedBaseOffset>& offset);

/// What the receiver status sentence describes.
struct ReceiverStatus
{
    /// The receiver finished configuration.
    bool configured = false;
    bool hasReceiver = false;
    /// An Automatic connection that has not identified the receiver yet.
    bool identifying = false;
    bool reconnecting = false;
    RTKSettings::ReceiverRole role = RTKSettings::ConfiguredBase;
    bool forwardingCorrections = false;
    GPSFixQuality fixType = GPSFixQuality::Unknown;
    int baseMode = -1;
    GPSType family = GPSType::automatic;
    std::optional<GPSFixedBaseCheck> fixedCheck = std::nullopt;
    std::optional<GPSFixedBaseOffset> rtcmOffset = std::nullopt;
    SurveyState survey = SurveyState::Inactive;
    bool correctionsWithheld = false;
};

/// The receiver status sentence; empty when no receiver is connected or being connected.
[[nodiscard]] QString receiverStatus(const ReceiverStatus& status);

}  // namespace GPSReceiverMessages
