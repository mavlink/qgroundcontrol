#include "GPSObservation.h"

#include <algorithm>
#include <cmath>

#include <QtCore/QDateTime>
#include <QtCore/QTimeZone>
#include <QtCore/QtMath>

#include "GPSReceiverConfig.h"
#include "GPSReceiverReports.h"
#include "GeoidHeight.h"

namespace {

constexpr double MAX_DIRECTION_ACCURACY_DEGREES = 30;

std::optional<double> mslFromEllipsoid(const QGeoCoordinate& coordinate, double ellipsoidMeters)
{
    const auto geoidMeters = qIsFinite(ellipsoidMeters) ? geoidHeight(coordinate) : std::nullopt;
    return geoidMeters ? std::optional(ellipsoidMeters - *geoidMeters) : std::nullopt;
}

}  // namespace

GPSObservation GPSObservation::fromNavigation(const GPSNavigationValues& navigation, quint64 receivedAtUs)
{
    GPSObservation observation;
    observation.monotonicTimestampUs = receivedAtUs;
    observation.fixQuality = navigation.fixType;
    observation.receiverFixValid = navigation.fixType != FixQuality::Unknown && navigation.fixType != FixQuality::NoFix;
    if (qIsFinite(navigation.latitudeDegrees) && qIsFinite(navigation.longitudeDegrees)) {
        QGeoCoordinate coordinate(navigation.latitudeDegrees, navigation.longitudeDegrees);
        const auto altitudeMsl =
            qIsFinite(navigation.altitudeMslMeters) ? std::optional(navigation.altitudeMslMeters) : mslFromEllipsoid(coordinate, navigation.altitudeEllipsoidMeters);
        if (altitudeMsl) {
            coordinate.setAltitude(*altitudeMsl);
            observation.altitudeDatum = GPSAltitudeDatum::MeanSeaLevel;
        }
        const QDateTime timestamp =
            navigation.utcTimeUs ? QDateTime::fromMSecsSinceEpoch(static_cast<qint64>(navigation.utcTimeUs / 1000), QTimeZone::UTC) : QDateTime::currentDateTimeUtc();
        observation.position = QGeoPositionInfo(coordinate, timestamp);
    }
    const auto setAttribute = [&observation](QGeoPositionInfo::Attribute attribute, double value, bool allowZero) {
        if (qIsFinite(value) && (value > 0 || (allowZero && value == 0))) {
            observation.position.setAttribute(attribute, value);
        }
    };
    // Receivers without a metric estimate, such as NMEA without GST, fall back to DOP.
    const auto accuracy = [](float meters, float dop) { return qIsFinite(meters) && meters > 0 ? meters : (qIsFinite(dop) && dop > 0 ? accuracyFromDop(dop) : qQNaN()); };
    setAttribute(QGeoPositionInfo::HorizontalAccuracy, accuracy(navigation.horizontalAccuracyMeters, navigation.horizontalDop), false);
    setAttribute(QGeoPositionInfo::VerticalAccuracy, accuracy(navigation.verticalAccuracyMeters, navigation.verticalDop), false);
    setAttribute(QGeoPositionInfo::GroundSpeed, navigation.speedMetersPerSecond, true);
    if (qIsFinite(navigation.courseRadians)) {
        const double degrees = std::fmod(qRadiansToDegrees(static_cast<double>(navigation.courseRadians)), 360.0);
        observation.position.setAttribute(QGeoPositionInfo::Direction, degrees < 0 ? degrees + 360.0 : degrees);
        setAttribute(QGeoPositionInfo::DirectionAccuracy, qRadiansToDegrees(static_cast<double>(navigation.courseAccuracyRadians)), true);
    }
    if (qIsFinite(navigation.altitudeEllipsoidMeters)) {
        observation.altitudeEllipsoidMeters = navigation.altitudeEllipsoidMeters;
    }
    if (qIsFinite(navigation.velocityDownMetersPerSecond)) {
        observation.velocityDownMetersPerSecond = navigation.velocityDownMetersPerSecond;
    }
    // NMEA reports a heading without its accuracy.
    if (qIsFinite(navigation.headingDegrees) && !(navigation.headingAccuracyDegrees > MAX_DIRECTION_ACCURACY_DEGREES)) {
        observation.antennaHeadingDegrees = navigation.headingDegrees;
    }
    if (navigation.satellitesUsed) {
        observation.satellitesUsed = static_cast<int>(*navigation.satellitesUsed);
    }
    if (qIsFinite(navigation.horizontalDop) && navigation.horizontalDop > 0) {
        observation.horizontalDop = navigation.horizontalDop;
    }
    return observation;
}

GPSObservation GPSObservation::fromSurveyedPosition(const GPSEllipsoidPosition& position, double accuracyMeters, quint64 receivedAtUs, std::optional<double> geoidSeparationMeters)
{
    // A declared position with no stated accuracy is still a precise, operator-supplied position.
    constexpr double MINIMUM_ACCURACY_METERS = 0.01;
    GPSObservation observation;
    observation.monotonicTimestampUs = receivedAtUs;
    observation.fixQuality = FixQuality::Fix3D;
    observation.receiverFixValid = true;
    if (qIsFinite(position.latitudeDegrees) && qIsFinite(position.longitudeDegrees) && qIsFinite(accuracyMeters)) {
        const double accuracy = (std::max) (accuracyMeters, MINIMUM_ACCURACY_METERS);
        QGeoCoordinate coordinate(position.latitudeDegrees, position.longitudeDegrees);
        const auto separation = geoidSeparationMeters ? geoidSeparationMeters : geoidHeight(coordinate);
        const bool heightKnown = separation && qIsFinite(position.altitudeMeters);
        if (heightKnown) {
            coordinate.setAltitude(position.altitudeMeters - *separation);
            observation.altitudeDatum = GPSAltitudeDatum::MeanSeaLevel;
        }
        observation.position = QGeoPositionInfo(coordinate, QDateTime::currentDateTimeUtc());
        observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, accuracy);
        if (heightKnown) {
            observation.position.setAttribute(QGeoPositionInfo::VerticalAccuracy, accuracy);
        }
    }
    if (qIsFinite(position.altitudeMeters)) {
        observation.altitudeEllipsoidMeters = position.altitudeMeters;
    }
    return observation;
}

double GPSObservation::accuracyFromDop(double dop)
{
    constexpr double USER_EQUIVALENT_RANGE_ERROR_METERS = 5.1;
    constexpr double CONFIDENCE_SCALE = 2.0;
    return dop * USER_EQUIVALENT_RANGE_ERROR_METERS * CONFIDENCE_SCALE;
}

std::optional<GPSObservation> GPSObservation::projected(PositionUse use) const
{
    if (!hasNavigationSolution() || (use != PositionUse::Gga && !usable())) {
        return std::nullopt;
    }
    GPSObservation accepted = *this;
    switch (use) {
    case PositionUse::Gga:
    case PositionUse::Motion:
        break;
    case PositionUse::GroundStation:
        accepted.position.setCoordinate(coordinate());
        if (accepted.position.coordinate().type() != QGeoCoordinate::Coordinate3D) {
            accepted.position.removeAttribute(QGeoPositionInfo::VerticalAccuracy);
        }
        break;
    case PositionUse::RemoteID: {
        std::optional<double> ellipsoidMeters = altitudeEllipsoidMeters;
        if (altitudeDatum == GPSAltitudeDatum::MeanSeaLevel && !(ellipsoidMeters && qIsFinite(*ellipsoidMeters))) {
            if (const auto geoidMeters = geoidHeight(position.coordinate())) {
                ellipsoidMeters = position.coordinate().altitude() + *geoidMeters;
            }
        }
        if (ellipsoidMeters && qIsFinite(*ellipsoidMeters)) {
            auto ellipsoidCoordinate = accepted.position.coordinate();
            ellipsoidCoordinate.setAltitude(*ellipsoidMeters);
            accepted.position.setCoordinate(ellipsoidCoordinate);
            accepted.altitudeDatum = GPSAltitudeDatum::Ellipsoid;
        } else if (!qIsFinite(accepted.position.coordinate().altitude())) {
            auto horizontalCoordinate = accepted.position.coordinate();
            horizontalCoordinate.setAltitude(qQNaN());
            accepted.position.setCoordinate(horizontalCoordinate);
            accepted.position.removeAttribute(QGeoPositionInfo::VerticalAccuracy);
            accepted.altitudeDatum = GPSAltitudeDatum::Unknown;
        }
        // Otherwise the altitude keeps its datum, which the consumer checks before calling it geodetic.
        break;
    }
    }
    if (use == PositionUse::Motion) {
        const double course = heading();
        if (qIsFinite(course)) {
            accepted.position.setAttribute(QGeoPositionInfo::Direction, course);
        } else {
            accepted.position.removeAttribute(QGeoPositionInfo::Direction);
            accepted.position.removeAttribute(QGeoPositionInfo::DirectionAccuracy);
        }
    }
    return accepted;
}

bool GPSObservation::hasNavigationSolution() const
{
    return position.isValid() && receiverFixValid.value_or(true) && fixQuality != FixQuality::NoFix;
}

bool GPSObservation::usable() const
{
    const double accuracy = position.attribute(QGeoPositionInfo::HorizontalAccuracy);
    return hasNavigationSolution() && fixQuality != FixQuality::Static && position.hasAttribute(QGeoPositionInfo::HorizontalAccuracy) && qIsFinite(accuracy) && accuracy > 0 &&
        accuracy <= 100;
}

QGeoCoordinate GPSObservation::coordinate() const
{
    if (!usable()) {
        return {};
    }
    QGeoCoordinate coordinate(position.coordinate().latitude(), position.coordinate().longitude());
    const double accuracy = position.attribute(QGeoPositionInfo::VerticalAccuracy);
    if (position.hasAttribute(QGeoPositionInfo::VerticalAccuracy) && qIsFinite(accuracy) && accuracy > 0 && accuracy <= 10 && qIsFinite(position.coordinate().altitude())) {
        coordinate.setAltitude(position.coordinate().altitude());
    }
    return coordinate;
}

std::optional<double> GPSObservation::altitudeMslMeters() const
{
    const double altitude = position.coordinate().altitude();
    switch (altitudeDatum) {
    case GPSAltitudeDatum::MeanSeaLevel:
        return qIsFinite(altitude) ? std::optional(altitude) : std::nullopt;
    case GPSAltitudeDatum::Ellipsoid:
        return mslFromEllipsoid(position.coordinate(), altitude);
    case GPSAltitudeDatum::Unknown:
        break;
    }
    return std::nullopt;
}

double GPSObservation::heading() const
{
    const double direction = position.attribute(QGeoPositionInfo::Direction);
    const double speed = position.attribute(QGeoPositionInfo::GroundSpeed);
    const double accuracy = position.attribute(QGeoPositionInfo::DirectionAccuracy);
    const bool accuracyAcceptable =
        !position.hasAttribute(QGeoPositionInfo::DirectionAccuracy) || (qIsFinite(accuracy) && accuracy >= 0 && accuracy <= MAX_DIRECTION_ACCURACY_DEGREES);
    // Course over ground is unreliable when nearly stationary.
    if (!usable() || !position.hasAttribute(QGeoPositionInfo::Direction) || !qIsFinite(direction) || direction < 0 || direction > 360 ||
        !position.hasAttribute(QGeoPositionInfo::GroundSpeed) || !qIsFinite(speed) || speed < 0.5 || !accuracyAcceptable) {
        return qQNaN();
    }
    return direction == 360 ? 0 : direction;
}
