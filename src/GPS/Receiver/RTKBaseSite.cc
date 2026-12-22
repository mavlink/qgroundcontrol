#include "RTKBaseSite.h"

#include <cmath>
#include <limits>

#include "GPSProtocolMath.h"
#include "GPSReceiverConfig.h"
#include "JsonValidation.h"
#include "SavedList.h"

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
    return SavedList::validName(name) && validPosition();
}

std::optional<RTKBaseSite> RTKBaseSite::fromJson(const QJsonObject& object)
{
    QString error;
    if (!JsonParsing::validateKeys(
            object,
            {
                {kSiteName.data(), QJsonValue::String, true},
                {kSiteLatitude.data(), QJsonValue::Double, true},
                {kSiteLongitude.data(), QJsonValue::Double, true},
                {kSiteAltitude.data(), QJsonValue::Double, true},
                {kSiteAccuracy.data(), QJsonValue::Double, true},
                {kSiteAntennaHeight.data(), QJsonValue::Double, false},
            },
            error)) {
        return std::nullopt;
    }
    const RTKBaseSite site{
        .name = object.value(kSiteName).toString().trimmed(),
        .latitude = object.value(kSiteLatitude).toDouble(),
        .longitude = object.value(kSiteLongitude).toDouble(),
        .altitude = object.value(kSiteAltitude).toDouble(),
        .accuracy = object.value(kSiteAccuracy).toDouble(),
        .antennaHeight = object.value(kSiteAntennaHeight).toDouble()};
    return site.valid() ? std::optional(site) : std::nullopt;
}

QJsonObject RTKBaseSite::toJson() const
{
    return {{kSiteName, name}, {kSiteLatitude, latitude}, {kSiteLongitude, longitude}, {kSiteAltitude, altitude}, {kSiteAccuracy, accuracy}, {kSiteAntennaHeight, antennaHeight}};
}
