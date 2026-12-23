#include "GPSNMEAStream.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "GPSCommandChannel.h"
#include "GPSDeadline.h"
#include "GPSFamilyProtocol.h"
#include "GPSProtocolMath.h"
#include "NMEASentence.h"

namespace {

void applyNavigationEpoch(GPSDecodedPosition& report, const NMEA::NavigationEpoch& epoch, GPSDecodeContext& context)
{
    report.navigation.latitudeDegrees = epoch.latitude;
    report.navigation.longitudeDegrees = epoch.longitude;
    report.navigation.altitudeMslMeters = epoch.altitudeMslMeters.value_or(std::numeric_limits<double>::quiet_NaN());
    report.navigation.altitudeEllipsoidMeters = epoch.altitudeEllipsoidMeters().value_or(std::numeric_limits<double>::quiet_NaN());
    report.navigation.horizontalDop = static_cast<float>(epoch.horizontalDop.value_or(NAN));
    report.navigation.verticalDop = static_cast<float>(epoch.verticalDop.value_or(NAN));
    report.navigation.horizontalAccuracyMeters = static_cast<float>(epoch.horizontalAccuracyMeters.value_or(NAN));
    report.navigation.verticalAccuracyMeters = static_cast<float>(epoch.verticalAccuracyMeters.value_or(NAN));
    report.navigation.satellitesUsed = gpsSatellitesUsed(epoch.satellitesUsed);
    report.navigation.correctionAge = epoch.correctionAgeSeconds ? std::optional(GPSCorrectionAge::exactly(*epoch.correctionAgeSeconds)) : std::nullopt;
    report.navigation.fixType = epoch.fixQuality;
    report.navigation.timestampUs = epoch.positionReceivedAtUs;
    report.navigation.speedMetersPerSecond = static_cast<float>(epoch.speedMetersPerSecond.value_or(NAN));
    report.navigation.courseRadians = epoch.courseDegrees ? static_cast<float>(*epoch.courseDegrees * GPSProtocolMath::DEG_TO_RAD) : NAN;
    report.velocityValid = epoch.speedMetersPerSecond || epoch.courseDegrees;
    context.publishSatelliteUsage(report.navigation.satellitesUsed);
}

}  // namespace

GPSNMEAStream::GPSNMEAStream(Navigation navigation)
    : _navigation(navigation)
{}

void GPSNMEAStream::reset(GPSStreamDemux& stream)
{
    stream.reset();
    _satelliteAssembler.clear();
    _pendingSatellites.clear();
    _navigationAssembler.reset();
    _position = {};
}

GPSReceiveUpdates GPSNMEAStream::_decodeRTCM(const GPSFrame& frame, GPSDecodeContext& context)
{
    if (_rtcmEnabled) {
        context.publishRTCM(frame.bytes);
    }
    return {};
}

GPSReceiveUpdates GPSNMEAStream::_decodeStandard(std::string_view line, GPSDecodeContext& context)
{
    const auto sentence = NMEA::sentence(line);
    if (!sentence) {
        return {};
    }
    const uint64_t now = context.nowUs();
    GPSReceiveUpdates updates = GPSReceiveUpdate::Activity;
    if (const auto heading = NMEA::trueHeading(*sentence)) {
        context.publishHeading(*heading);
        return updates;
    }
    const NMEA::NavigationSentence input{*sentence};
    if (_navigationAssembler.isDelayed(input, now)) {
        return updates;
    }
    auto satelliteUpdate = _satelliteAssembler.ingest(input, now);
    _pendingSatellites = std::move(satelliteUpdate.completed);
    if (_navigation == Navigation::ReceiverSpecific || (sentence->type() == "GSA" && !satelliteUpdate.accepted)) {
        return updates;
    }
    const auto update = _navigationAssembler.ingest(input, now);
    if (!update) {
        return updates;
    }
    const bool fixLost = update->type == NMEA::NavigationUpdate::Type::FixLoss;
    if (fixLost || update->type == NMEA::NavigationUpdate::Type::RepeatedLoss) {
        const uint8_t used = fixLost ? gpsSatellitesUsed(update->epoch.satellitesUsed).value_or(0) : 0;
        if (fixLost) {
            _position = {};
            _position.navigation.timestampUs = now;
            _position.navigation.fixType = GPSPositionReport::FixType::NoFix;
            _position.navigation.satellitesUsed = used;
            updates |= GPSReceiveUpdate::Position;
        }
        if (used == 0) {
            // Deliver any completed epoch before the loss. Pending GSA membership belongs to the old fix too.
            _publishSatellites(context);
            _satelliteAssembler.clearUsage();
        }
        context.publishSatelliteUsage(used);
    } else if (update->type == NMEA::NavigationUpdate::Type::SatelliteUsage) {
        context.publishSatelliteUsage(gpsSatellitesUsed(update->epoch.satellitesUsed), update->epoch.positionReceivedAtUs);
    } else {
        if (update->preceding) {
            applyNavigationEpoch(_position, *update->preceding, context);
            context.publishPosition(_position);
        }
        applyNavigationEpoch(_position, update->epoch, context);
        updates |= GPSReceiveUpdate::Position;
    }
    return updates;
}

GPSReceiveUpdates GPSNMEAStream::_finishLine(GPSReceiveUpdates updates, GPSDecodeContext& context)
{
    _publishSatellites(context);
    if (updates & GPSReceiveUpdate::Position) {
        context.publishPosition(_position);
    }
    return updates;
}

void GPSNMEAStream::flush(GPSDecodeContext& context)
{
    _pendingSatellites = _satelliteAssembler.flushDue(context.nowUs());
    _publishSatellites(context);
}

std::chrono::milliseconds GPSNMEAStream::limitReceiveTimeout(std::chrono::milliseconds timeout, uint64_t nowUs) const
{
    if (const auto deadline = _satelliteAssembler.deadlineUs()) {
        timeout = std::min(timeout, GPSDeadline{*deadline}.remaining(nowUs));
    }
    return timeout;
}

GPSReceiveUpdates GPSNMEAStream::receive(GPSCommandChannel& channel, std::chrono::milliseconds timeout) const
{
    const GPSReceiveUpdates updates = channel.receiveCycle(limitReceiveTimeout(timeout, channel.nowUs()));
    channel.serviceControls();
    return updates;
}

void GPSNMEAStream::_publishSatellites(GPSDecodeContext& context)
{
    // Publish all systems together so consumers never see a mix of two epochs.
    if (!_pendingSatellites.isEmpty()) {
        context.publishSatellites({.fullSnapshot = false, .constellations = std::move(_pendingSatellites)});
    }
}
