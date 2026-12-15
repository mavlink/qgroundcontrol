#include "GPSReceiverMessages.h"

#include <cmath>

#include <QtCore/QStringList>

#include "FactMetaData.h"
#include "GPSProtocolMath.h"
#include "GPSReceiver.h"
#include "GPSReceiverDescriptor.h"

namespace {

QString distanceText(double meters, int decimals)
{
    return QStringLiteral("%L1 %2")
        .arg(FactMetaData::metersToAppSettingsHorizontalDistanceUnits(meters).toDouble(), 0, 'f', decimals)
        .arg(FactMetaData::appSettingsHorizontalDistanceUnitsString());
}

QString fixedBaseDistance(double distanceMeters, double limit)
{
    const int decimals = std::abs(distanceMeters - limit) <= 0.05 ? 2 : 1;
    const QString distance = distanceText(distanceMeters, decimals);
    // Even two decimal places can round a mismatch back to the displayed limit.
    if (GPSProtocolMath::exceedsDistanceLimit(distanceMeters, limit) && distance == distanceText(limit, decimals)) {
        return GPSReceiver::tr("over %1", "Distance just above the fixed base warning threshold").arg(distance);
    }
    return distance;
}

}  // namespace

namespace GPSReceiverMessages {

bool rtcmPositionMismatch(const std::optional<GPSFixedBaseOffset>& offset)
{
    return offset && GPSProtocolMath::exceedsDistanceLimit(offset->distanceMeters, RTCM_POSITION_TOLERANCE_METERS);
}

Failure sessionEnded(GPSReceiverSessionOutcome outcome, GPSConnectionError error, const QString& detail, bool portRemoved)
{
    if (portRemoved || outcome == GPSReceiverSessionOutcome::Unplugged || outcome == GPSReceiverSessionOutcome::WaitingForPort) {
        const QString message = outcome == GPSReceiverSessionOutcome::WaitingForPort ? GPSReceiver::tr("Receiver unplugged. Reconnecting when it is plugged back in.")
            : outcome == GPSReceiverSessionOutcome::Unplugged
            ? GPSReceiver::tr("Receiver unplugged.")
            : GPSReceiver::tr("Receiver unplugged. Select a device and reconnect.");
        return {GPSReceiver::tr("Unplugged"), GPSReceiver::tr("Reconnect the receiver and check that the selected USB device returns."), message};
    }
    const bool retrying = outcome == GPSReceiverSessionOutcome::AutoRetrying || outcome == GPSReceiverSessionOutcome::Retrying;
    const auto message = [&detail](const QString& summary, const QString& withDetail) { return detail.isEmpty() ? summary : withDetail.arg(detail); };
    switch (error) {
    case GPSConnectionError::PermissionDenied:
        return {GPSReceiver::tr("Access denied"), GPSReceiver::tr("Allow access in system settings, then connect again."),
                GPSReceiver::tr("%1. Allow access in system settings, then select Connect.").arg(detail.isEmpty() ? GPSReceiver::tr("Receiver access denied") : detail)};
    case GPSConnectionError::OpenFailed:
        return {GPSReceiver::tr("Open failed"), GPSReceiver::tr("Check the address or serial port, access permissions and whether another program is using it."),
                retrying ? message(GPSReceiver::tr("Failed to open the receiver. Reconnecting automatically."),
                                   GPSReceiver::tr("Failed to open the receiver: %1. Reconnecting automatically."))
                         : message(GPSReceiver::tr("Failed to open the receiver. Check the device or network address, permissions, and other connections."),
                                   GPSReceiver::tr("Failed to open the receiver: %1."))};
    case GPSConnectionError::DetectionFailed:
        return {
            GPSReceiver::tr("Detection failed"), GPSReceiver::tr("Check the receiver type and baud rate. Select Passive to read an existing output stream."),
            retrying
                ? message(GPSReceiver::tr("Receiver detection failed. Reconnecting automatically."), GPSReceiver::tr("Receiver detection failed: %1. Reconnecting automatically."))
                : message(GPSReceiver::tr("Receiver detection failed. Check the receiver type and baud rate."), GPSReceiver::tr("Receiver detection failed: %1"))};
    case GPSConnectionError::ConfigFailed:
    case GPSConnectionError::ConsentRequired:
    case GPSConnectionError::DifferentReceiver:
        return {GPSReceiver::tr("Configuration failed"), GPSReceiver::tr("Check that the receiver supports the selected base mode and settings."),
                retrying ? message(GPSReceiver::tr("Receiver configuration failed. Reconnecting automatically."),
                                   GPSReceiver::tr("Receiver configuration failed: %1. Reconnecting automatically."))
                         : message(GPSReceiver::tr("Receiver configuration failed. Check the receiver type, baud rate, and base mode."),
                                   GPSReceiver::tr("Receiver configuration failed: %1"))};
    case GPSConnectionError::ProtocolError:
        return {GPSReceiver::tr("Protocol error"), GPSReceiver::tr("Check the receiver's output protocol and baud rate."),
                retrying
                    ? message(GPSReceiver::tr("Receiver protocol error. Reconnecting automatically."), GPSReceiver::tr("Receiver protocol error: %1. Reconnecting automatically."))
                    : message(GPSReceiver::tr("Receiver protocol error. Check the receiver type and reconnect."),
                              GPSReceiver::tr("Receiver protocol error: %1. Check the receiver type and reconnect."))};
    case GPSConnectionError::None:
        if (!retrying) {
            return {};
        }
        [[fallthrough]];
    case GPSConnectionError::DeviceError:
        return {
            GPSReceiver::tr("Connection lost"), GPSReceiver::tr("Check receiver power, cabling and network connectivity."),
            retrying
                ? message(GPSReceiver::tr("Receiver connection lost. Reconnecting automatically."), GPSReceiver::tr("Receiver connection lost: %1. Reconnecting automatically."))
                : message(GPSReceiver::tr("Receiver connection lost. Check the device and reconnect."),
                          GPSReceiver::tr("Receiver connection lost: %1. Check the device and reconnect."))};
    }
    return {};
}

QString consentRefused(const QString& detail, GPSType family)
{
    //: %1 explains the failure; %2 is a receiver manufacturer, such as Quectel
    return GPSReceiver::tr(
               "Receiver configuration failed: %1. Automatic connections never save settings to "
               "the receiver's flash. To let QGroundControl save the %2 receiver's settings, "
               "connect manually and allow flash save and restart.")
        .arg(detail, gpsReceiverName(family));
}

QString inputProblem(GPSInputProblem problem, std::optional<GPSType> detected, const QString& endpoint, bool forwardingCorrections, bool positionOnly)
{
    switch (problem) {
    case GPSInputProblem::None:
        break;
    case GPSInputProblem::NoData:
        //: %1 is the receiver's serial device or network address
        return GPSReceiver::tr("No data from the receiver on %1. Check the device and that no other program is using it.").arg(endpoint);
    case GPSInputProblem::NotGNSS:
        return GPSReceiver::tr("Receiving data that isn't GNSS output. Check the device and baud rate.");
    case GPSInputProblem::NoPositions:
        switch (detected.value_or(GPSType::passive)) {
        case GPSType::ublox:
            return GPSReceiver::tr("Receiving u-blox UBX data without position messages. Enable NAV-PVT or NMEA output.");
        case GPSType::septentrio:
            return GPSReceiver::tr(
                "Receiving Septentrio SBF data without position messages. Enable PVTGeodetic or NMEA "
                "output.");
        default:
            return GPSReceiver::tr("Receiving NMEA data without position messages. Enable GGA or GNS output.");
        }
    case GPSInputProblem::CorrectionsOnly:
        if (positionOnly) {
            return GPSReceiver::tr("The position receiver is only sending RTCM corrections. Enable NMEA GGA or GNS, u-blox NAV-PVT or Septentrio PVTGeodetic output.");
        }
        // Forwarding them is all a corrections-only receiver needs to do.
        return forwardingCorrections
            ? QString()
            : GPSReceiver::tr(
                  "Receiving RTCM corrections without position messages. Turn on "
                  "Forward receiver RTCM to send them to vehicles.");
    }
    return {};
}

QString outputOverflow(bool correctionsEnabled, bool compactObservations)
{
    if (!correctionsEnabled) {
        return GPSReceiver::tr(
            "The receiver reported an output buffer overflow. Some data may have been lost. "
            "If this continues, try a higher baud rate or reduce the receiver's output.");
    }
    if (compactObservations) {
        return GPSReceiver::tr(
            "The receiver reported an output buffer overflow. Some corrections may have been lost. "
            "If this continues, try a higher baud rate.");
    }
    //: "Compact RTCM corrections (MSM4)" is the label of the base receiver setting
    return GPSReceiver::tr(
        "The receiver reported an output buffer overflow. Some corrections may have been lost. "
        "If this continues, try a higher baud rate or turn on Compact RTCM corrections (MSM4).");
}

QString correctionAge(const GPSCorrectionAge& age)
{
    const auto seconds = [](double value) { return QLocale().toString(value, 'f', value < 10 && value != std::floor(value) ? 1 : 0); };
    if (std::isinf(age.maximumSeconds)) {
        return GPSReceiver::tr("over %1 s", "Age of corrections in seconds").arg(seconds(age.minimumSeconds));
    }
    if (age.minimumSeconds != age.maximumSeconds) {
        return GPSReceiver::tr("%1–%2 s", "Range of the age of corrections in seconds").arg(seconds(age.minimumSeconds), seconds(age.maximumSeconds));
    }
    return GPSReceiver::tr("%1 s", "Age of corrections in seconds").arg(seconds(age.minimumSeconds));
}

QString fixLabel(GPSFixQuality fixType)
{
    switch (fixType) {
    case GPSFixQuality::NoFix:
        return GPSReceiver::tr("No fix");
    case GPSFixQuality::Fix2D:
        return GPSReceiver::tr("2D");
    case GPSFixQuality::Fix3D:
        return GPSReceiver::tr("3D");
    case GPSFixQuality::Differential:
        return GPSReceiver::tr("DGPS");
    case GPSFixQuality::RTKFloat:
        return GPSReceiver::tr("Float", "RTK float fix");
    case GPSFixQuality::RTKFixed:
        return GPSReceiver::tr("Fixed", "RTK fixed fix");
    case GPSFixQuality::Static:
        return GPSReceiver::tr("Static", "Position held by a receiver set up as a base");
    case GPSFixQuality::Extrapolated:
        return GPSReceiver::tr("DR", "Dead reckoning (extrapolated) fix");
    case GPSFixQuality::Unknown:
        break;
    }
    return {};
}

QString receiverStatus(const ReceiverStatus& status)
{
    using Mode = BaseModeDefinition::Mode;
    if (status.fixedCheck && status.fixedCheck->result == GPSFixedBaseCheck::Result::Waiting) {
        if (status.family == GPSType::ublox) {
            return GPSReceiver::tr(
                       "Waiting for the receiver's own position. Corrections are on hold. If no suitable fix arrives within %1 seconds, the base will use the fixed position "
                       "without checking it.")
                .arg(GPSFixedBaseCheck::WAIT.count());
        }
        return GPSReceiver::tr("Waiting for the receiver's own position to check the fixed base coordinates. Corrections are on hold.");
    }
    if (!status.configured) {
        if (status.hasReceiver) {
            return status.identifying ? GPSReceiver::tr("Identifying receiver...") : GPSReceiver::tr("Connecting to receiver...");
        }
        return status.reconnecting ? GPSReceiver::tr("Connecting automatically...") : QString();
    }
    if (status.role == RTKSettings::Passive) {
        // A base that only supplies corrections is expected to hold its position.
        if (status.fixType == GPSFixQuality::Static && !status.forwardingCorrections) {
            return GPSReceiver::tr(
                "This receiver is still set up as a base. Its position stays the same when it moves. "
                "To clear a temporary base setup, turn the receiver off and on.");
        }
        return status.forwardingCorrections ? GPSReceiver::tr("Passive receiver connected; forwarding its RTCM") : GPSReceiver::tr("Passive receiver connected; position only");
    }
    const bool surveying = status.survey != SurveyState::Inactive;
    if (status.correctionsWithheld) {
        if (status.baseMode == static_cast<int>(Mode::BaseSurveyIn)) {
            switch (status.survey) {
            case SurveyState::Observing:
                return GPSReceiver::tr("Survey-In is collecting observations for the minimum time. Corrections are on hold.");
            case SurveyState::AwaitingAccuracy:
                return GPSReceiver::tr("Waiting for a survey accuracy estimate. Corrections are on hold.");
            case SurveyState::AboveLimit:
                return GPSReceiver::tr("Minimum time reached. Waiting for the survey to meet the accuracy limit. Corrections are on hold.");
            case SurveyState::Overdue:
                return GPSReceiver::tr("Survey-In is still above the accuracy limit. Corrections are on hold. Check that the antenna has a clear view of the sky.");
            case SurveyState::Confirming:
                return GPSReceiver::tr("Waiting for receiver confirmation that Survey-In is complete. Corrections are on hold.");
            case SurveyState::Active:
                return GPSReceiver::tr("Survey-In active. Corrections are on hold.");
            case SurveyState::Inactive:
                break;
            }
        }
        if (surveying && status.baseMode == static_cast<int>(Mode::BaseReceiverAveraging)) {
            return GPSReceiver::tr("Receiver-managed averaging active. Corrections are on hold.");
        }
        return GPSReceiver::tr("Waiting for a valid base position before forwarding corrections.");
    }
    if (status.baseMode == static_cast<int>(Mode::BaseReceiverAveraging)) {
        return GPSReceiver::tr("Receiver-managed averaging — no accuracy guarantee");
    }
    if (status.baseMode == static_cast<int>(Mode::BaseFixed)) {
        QStringList messages;
        if (status.fixedCheck) {
            const auto& check = *status.fixedCheck;
            switch (check.result) {
            case GPSFixedBaseCheck::Result::Implausible:
                messages << GPSReceiver::tr("The fixed base is %1 from the receiver's measured position. Check the site, coordinates and height.")
                                .arg(fixedBaseDistance(check.distanceMeters, GPSFixedBaseCheck::PLAUSIBLE_DISTANCE_METERS));
                break;
            case GPSFixedBaseCheck::Result::Plausible:
                messages << GPSReceiver::tr("Fixed position is %1 from the receiver's measured position.")
                                .arg(fixedBaseDistance(check.distanceMeters, GPSFixedBaseCheck::PLAUSIBLE_DISTANCE_METERS));
                break;
            case GPSFixedBaseCheck::Result::Unchecked:
                messages << GPSReceiver::tr("No independent fix was available to check the fixed position.");
                break;
            case GPSFixedBaseCheck::Result::Waiting:
                break;
            }
            // The receiver's first fix after a restart can be tens of meters off, which would look like a wrong site.
            if (std::isfinite(check.distanceMeters) && std::isfinite(check.measuredAccuracyMeters)) {
                messages << GPSReceiver::tr("The estimated accuracy of the measured position is %1.").arg(distanceText(check.measuredAccuracyMeters, 1));
            }
        }
        if (const auto rtcm = status.rtcmOffset) {
            if (rtcmPositionMismatch(rtcm)) {
                const double height = FactMetaData::metersToAppSettingsVerticalDistanceUnits(rtcm->verticalMeters).toDouble();
                const auto horizontal = QStringLiteral("%L1 %2")
                                            .arg(FactMetaData::metersToAppSettingsHorizontalDistanceUnits(rtcm->horizontalMeters).toDouble(), 0, 'f', 2)
                                            .arg(FactMetaData::appSettingsHorizontalDistanceUnitsString());
                const auto vertical = QStringLiteral("%L1 %2").arg(std::abs(height) < 0.005 ? 0. : height, 0, 'f', 2).arg(FactMetaData::appSettingsVerticalDistanceUnitsString());
                messages << GPSReceiver::tr(
                                "The receiver's RTCM position differs from the configured antenna position by %1. "
                                "Horizontal offset %2. Height difference %3 (reported minus configured). Check the coordinates and antenna height.")
                                .arg(fixedBaseDistance(rtcm->distanceMeters, RTCM_POSITION_TOLERANCE_METERS), horizontal, vertical);
            } else {
                messages << GPSReceiver::tr("RTCM position matches the configured antenna position.");
            }
        }
        return messages.isEmpty() ? GPSReceiver::tr("Fixed position") : messages.join(QLatin1Char('\n'));
    }
    return surveying ? GPSReceiver::tr("Survey-In active") : GPSReceiver::tr("Receiver connected");
}

}  // namespace GPSReceiverMessages
