#include "RTKBaseSite.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "GPSProtocolMath.h"
#include "GPSReceiverConfig.h"

namespace {

// The keys of a saved base site.
constexpr QLatin1StringView kSiteName("name");
constexpr QLatin1StringView kSiteLatitude("latitude");
constexpr QLatin1StringView kSiteLongitude("longitude");
constexpr QLatin1StringView kSiteAltitude("altitude");
constexpr QLatin1StringView kSiteAccuracy("accuracy");
constexpr QLatin1StringView kSiteAntennaHeight("antennaHeight");

}  // namespace

bool RTKBaseSite::unusualHeight() const
{
    return GPSProtocolMath::exceedsDistanceLimit(-altitude, 1000.) || GPSProtocolMath::exceedsDistanceLimit(antennaAltitude(), 10000.);
}

bool RTKBaseSite::matchesPosition(const RTKBaseSite& other) const
{
    return latitude == other.latitude && longitude == other.longitude && altitude == other.altitude && static_cast<float>(accuracy) == static_cast<float>(other.accuracy) &&
        antennaHeight == other.antennaHeight;
}

bool RTKBaseSite::validPosition() const
{
    if (!std::isfinite(antennaHeight) || antennaHeight < 0. || antennaHeight > 100.) {
        return false;
    }
    if (accuracy < 0. || accuracy > (std::numeric_limits<float>::max)()) {
        return false;
    }
    const GPSBaseStationConfig::Fixed fixed{.position = {latitude, longitude, antennaAltitude()}, .accuracyMeters = static_cast<float>(accuracy)};
    return gpsValidateBaseStationConfig({.mode = fixed}) == GPSReceiverConfigError::None;
}

bool RTKBaseSite::valid() const
{
    return !name.isEmpty() && name.size() <= MAX_NAME_LENGTH && std::ranges::none_of(name, [](QChar ch) { return ch.category() == QChar::Other_Control; }) && validPosition();
}

std::optional<RTKBaseSite> RTKBaseSite::fromJson(const QJsonValue& entry)
{
    const QJsonObject object = entry.toObject();
    const QJsonValue name = object.value(kSiteName);
    const QJsonValue latitude = object.value(kSiteLatitude);
    const QJsonValue longitude = object.value(kSiteLongitude);
    const QJsonValue altitude = object.value(kSiteAltitude);
    const QJsonValue accuracy = object.value(kSiteAccuracy);
    const QJsonValue antennaHeight = object.value(kSiteAntennaHeight);
    if (!antennaHeight.isUndefined() && !antennaHeight.isDouble()) {
        return std::nullopt;
    }
    if (!name.isString() || !latitude.isDouble() || !longitude.isDouble() || !altitude.isDouble() || !accuracy.isDouble()) {
        return std::nullopt;
    }
    const RTKBaseSite site{
        .name = name.toString().trimmed(),
        .latitude = latitude.toDouble(),
        .longitude = longitude.toDouble(),
        .altitude = altitude.toDouble(),
        .accuracy = accuracy.toDouble(),
        .antennaHeight = antennaHeight.toDouble()};
    return site.valid() ? std::optional(site) : std::nullopt;
}

QJsonObject RTKBaseSite::toJson() const
{
    return {{kSiteName, name}, {kSiteLatitude, latitude}, {kSiteLongitude, longitude}, {kSiteAltitude, altitude}, {kSiteAccuracy, accuracy}, {kSiteAntennaHeight, antennaHeight}};
}
