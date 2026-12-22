#include "GPSSiteAveraging.h"

#include <cmath>
#include <utility>

#include <QtCore/QtMath>

#include "GPSReceiverReports.h"
#include "QGCLoggingCategory.h"
#include "RTKBaseSite.h"
#include "RTKSettings.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(GPSSiteAveragingLog, "GPS.Receiver.GPSSiteAveraging")

namespace {

constexpr double METERS_PER_DEGREE = 111320.;

bool measured(float accuracyMeters)
{
    return std::isfinite(accuracyMeters) && accuracyMeters > 0;
}

/// NMEA without GST reports no accuracy in meters, and a base site needs a real one.
bool canAverage(const GPSNavigationValues& navigation)
{
    return navigation.fixType == GPSFixQuality::RTKFixed && QGeoCoordinate(navigation.latitudeDegrees, navigation.longitudeDegrees).isValid() &&
        std::isfinite(navigation.altitudeEllipsoidMeters) && measured(navigation.horizontalAccuracyMeters) && measured(navigation.verticalAccuracyMeters);
}

double wrappedLongitude(double degrees)
{
    return std::remainder(degrees, 360.);
}

}  // namespace

GPSSiteAveraging::GPSSiteAveraging(QObject* parent)
    : QObject(parent)
{}

void GPSSiteAveraging::start()
{
    if (!_status.available) {
        return;
    }
    _samples.reset();
    _setStatus({.state = State::Averaging, .available = true});
}

void GPSSiteAveraging::cancel()
{
    _samples.reset();
    _setStatus(_stopped(_status.available));
}

bool GPSSiteAveraging::save(const QString& siteName)
{
    if (_status.state != State::Complete) {
        return false;
    }
    // The antenna itself was measured, so the site has no antenna height to add.
    const RTKBaseSite site{
        .name = siteName.trimmed(),
        .latitude = _status.position.latitude(),
        .longitude = _status.position.longitude(),
        .altitude = _status.position.altitude(),
        .accuracy = _status.accuracy};
    const bool saved = SettingsManager::instance()->rtkSettings()->saveBaseSite(site);
    Status status = _status;
    status.savedSite = saved ? site.name : QString();
    status.problem = saved ? QString() : tr("The base site could not be saved. Try again.");
    _setStatus(status);
    return saved;
}

void GPSSiteAveraging::addReport(const GPSNavigationValues& navigation, quint64 receivedAtUs)
{
    const bool available = canAverage(navigation);
    if (_status.state != State::Averaging) {
        Status status = _status;
        status.available = available;
        _setStatus(status);
        return;
    }
    if (!available) {
        // The receiver can return to a different, wrong solution, so an average never spans two.
        _samples.reset();
        _setStatus(_stopped(false, tr("The RTK fix was lost while averaging. Start again once it returns.")));
        return;
    }
    // Late metadata can repeat a position.
    if (_samples && receivedAtUs <= _samples->latestAtUs) {
        return;
    }
    Status status = _status;
    _addSample(status, navigation, receivedAtUs);
    _setStatus(status);
}

void GPSSiteAveraging::_addSample(Status& status, const GPSNavigationValues& navigation, quint64 receivedAtUs)
{
    if (!_samples) {
        _samples =
            Samples{.latitude = navigation.latitudeDegrees, .longitude = navigation.longitudeDegrees, .altitude = navigation.altitudeEllipsoidMeters, .startedAtUs = receivedAtUs};
    }
    Samples& samples = *_samples;
    const double latitudeOffset = navigation.latitudeDegrees - samples.latitude;
    const double longitudeOffset = wrappedLongitude(navigation.longitudeDegrees - samples.longitude);
    const double altitudeOffset = navigation.altitudeEllipsoidMeters - samples.altitude;
    const double east = longitudeOffset * METERS_PER_DEGREE * std::cos(qDegreesToRadians(samples.latitude));
    if (std::hypot(latitudeOffset * METERS_PER_DEGREE, east, altitudeOffset) > MAXIMUM_DISTANCE_METERS) {
        _samples.reset();
        status = _stopped(true, tr("The position moved while averaging. Keep the antenna still and start again."));
        return;
    }
    samples.latestAtUs = receivedAtUs;
    ++samples.count;
    samples.latitudeOffsets += latitudeOffset;
    samples.longitudeOffsets += longitudeOffset;
    samples.altitudeOffsets += altitudeOffset;
    samples.accuracies += std::hypot(navigation.horizontalAccuracyMeters, navigation.verticalAccuracyMeters);

    const std::chrono::microseconds elapsed(receivedAtUs - samples.startedAtUs);
    status.elapsedSeconds = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(elapsed).count());
    if (elapsed < DURATION) {
        return;
    }
    status.state = State::Complete;
    status.elapsedSeconds = durationSeconds();
    status.position = QGeoCoordinate(samples.latitude + samples.latitudeOffsets / samples.count, wrappedLongitude(samples.longitude + samples.longitudeOffsets / samples.count),
                                     samples.altitude + samples.altitudeOffsets / samples.count);
    status.accuracy = samples.accuracies / samples.count;
    _samples.reset();
}

void GPSSiteAveraging::interrupt()
{
    if (_status.state == State::Averaging) {
        _samples.reset();
        _setStatus(_stopped(false, tr("The receiver stopped reporting its position while averaging. Start again once it returns.")));
        return;
    }
    Status status = _status;
    status.available = false;
    _setStatus(status);
}

void GPSSiteAveraging::reset()
{
    _samples.reset();
    _setStatus({});
}

GPSSiteAveraging::Status GPSSiteAveraging::_stopped(bool available, const QString& problem)
{
    return {.available = available, .problem = problem};
}

void GPSSiteAveraging::_setStatus(const Status& status)
{
    if (_status == status) {
        return;
    }
    const State previous = std::exchange(_status, status).state;
    if (previous != status.state) {
        qCDebug(GPSSiteAveragingLog) << "State:" << status.state << status.problem;
    }
    emit changed();
}
