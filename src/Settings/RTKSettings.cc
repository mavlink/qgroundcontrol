#include "RTKSettings.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QSettings>

#include "AutoConnectSettings.h"
#include "GPSReceiverConfig.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(RTKSettingsLog, "GPS.Settings.RTKSettings")

namespace {

// Values persisted before receivers had roles.
constexpr int kLegacyPassiveManufacturer = 7;
constexpr QLatin1StringView kManufacturerMigrated("manufacturerMigrated");

enum LegacyNmeaSource
{
    NmeaDisabled = 0,
    NmeaUdp = 1,
    NmeaSerial = 2,
};

/// Before 5.1 autoConnectNmeaPort held the selected combo label or a serial device. Only the pseudo-locale ever
/// translated those labels, and their QML contexts are gone, so the source labels are the ones recognized.
LegacyNmeaSource legacyNmeaSourceFromPort(const QString& port)
{
    if (port.isEmpty() || port == QLatin1String("Disabled") || port == QLatin1String("Serial <none available>")) {
        return NmeaDisabled;
    }
    return port == QLatin1String("UDP Port") ? NmeaUdp : NmeaSerial;
}

/// Converts the keys of receivers without roles and of the separate NMEA GPS input.
void migrateLegacySettings()
{
    QSettings settings;
    settings.beginGroup(RTKSettings::settingsGroup);
    // Before receivers had roles, the manufacturer only filtered the settings shown and auto-connect chose the family
    // by board name, so a saved value falls back to Detect automatically. Old and new values share the key, so a marker
    // keeps a manufacturer chosen later. Only the legacy passive choice stores a role; otherwise the default applies.
    if (!settings.contains(kManufacturerMigrated)) {
        if (!settings.contains(RTKSettings::receiverRoleName)) {
            if (settings.value(RTKSettings::baseReceiverManufacturersName).toInt() == kLegacyPassiveManufacturer) {
                settings.setValue(RTKSettings::receiverRoleName, RTKSettings::Passive);
            }
            settings.remove(RTKSettings::baseReceiverManufacturersName);
        }
        settings.setValue(kManufacturerMigrated, true);
    }
    const bool receiverConfigured = !settings.value(RTKSettings::serialDeviceName).toString().trimmed().isEmpty();
    settings.endGroup();

    // Receiver auto-connect moved here from the AutoConnect group.
    settings.beginGroup(AutoConnectSettings::settingsGroup);
    const QVariant autoConnect = settings.value(QStringLiteral("autoConnectRTKGPS"));
    settings.remove(QStringLiteral("autoConnectRTKGPS"));
    settings.endGroup();
    settings.beginGroup(RTKSettings::settingsGroup);
    if (autoConnect.isValid() && !settings.contains(RTKSettings::autoConnectName)) {
        settings.setValue(RTKSettings::autoConnectName, autoConnect);
    }
    settings.endGroup();

    // The separate NMEA GPS input became a passive receiver that forwards no RTCM. Only one receiver remains: the input
    // replaces neither a configured receiver nor RTK auto-connect the user turned on, since that setting is saved only
    // when changed. Left at its default, the input the user chose wins over a base that may not exist.
    settings.beginGroup(AutoConnectSettings::settingsGroup);
    const QString nmeaPort = settings.value(QStringLiteral("autoConnectNmeaPort")).toString().trimmed();
    const int nmeaSource = settings.contains(QStringLiteral("nmeaSource")) ? settings.value(QStringLiteral("nmeaSource")).toInt() : legacyNmeaSourceFromPort(nmeaPort);
    const QVariant nmeaBaud = settings.value(QStringLiteral("autoConnectNmeaBaud"), 4800);
    const QVariant nmeaUdpPort = settings.value(QStringLiteral("nmeaUdpPort"));
    for (const auto* key : {"nmeaSource", "autoConnectNmeaPort", "autoConnectNmeaBaud", "nmeaUdpPort"}) {
        settings.remove(QLatin1String(key));
    }
    settings.endGroup();
    const bool nmeaInput = nmeaSource == NmeaUdp || (nmeaSource == NmeaSerial && !nmeaPort.isEmpty());
    const bool baseChosen = autoConnect.isValid() && autoConnect.toBool();
    if (receiverConfigured || baseChosen || !nmeaInput) {
        return;
    }
    settings.beginGroup(RTKSettings::settingsGroup);
    settings.setValue(RTKSettings::receiverRoleName, RTKSettings::Passive);
    settings.setValue(RTKSettings::forwardReceiverRtcmName, false);
    // The NMEA input always connected at startup.
    settings.setValue(RTKSettings::autoConnectName, true);
    if (nmeaSource == NmeaUdp) {
        settings.setValue(RTKSettings::connectionTypeName, RTKSettings::Udp);
        if (nmeaUdpPort.isValid()) {
            settings.setValue(RTKSettings::udpPortName, nmeaUdpPort);
        }
    } else {
        settings.setValue(RTKSettings::connectionTypeName, RTKSettings::Serial);
        settings.setValue(RTKSettings::serialDeviceName, nmeaPort);
        settings.setValue(RTKSettings::serialBaudRateName, nmeaBaud);
    }
    settings.endGroup();
}

// The keys of a saved base site.
constexpr QLatin1StringView kSiteName("name");
constexpr QLatin1StringView kSiteLatitude("latitude");
constexpr QLatin1StringView kSiteLongitude("longitude");
constexpr QLatin1StringView kSiteAltitude("altitude");
constexpr QLatin1StringView kSiteAccuracy("accuracy");
constexpr QLatin1StringView kSiteAntennaHeight("antennaHeight");

bool validBasePosition(const RTKBaseSite& site)
{
    // Check what the float settings will actually send, including the receiver's encoded range.
    if (!std::isfinite(site.antennaHeight) || site.antennaHeight < 0. || site.antennaHeight > 100.) {
        return false;
    }
    if (std::abs(site.altitude) > (std::numeric_limits<float>::max)() || site.accuracy < 0. || site.accuracy > (std::numeric_limits<float>::max)()) {
        return false;
    }
    const GPSBaseStationConfig::Fixed fixed{
        .position = {site.latitude, site.longitude, static_cast<float>(site.altitude) + site.antennaHeight}, .accuracyMeters = static_cast<float>(site.accuracy)};
    return gpsValidateBaseStationConfig({.mode = fixed}) == GPSReceiverConfigError::None;
}

bool validBaseSite(const RTKBaseSite& site)
{
    return !site.name.isEmpty() && site.name.size() <= RTKSettings::MaxBaseSiteNameLength &&
        std::ranges::none_of(site.name, [](QChar ch) { return ch.category() == QChar::Other_Control; }) && validBasePosition(site);
}

/// The site a saved entry holds; empty for an entry that is not a valid site.
std::optional<RTKBaseSite> baseSiteFromJson(const QJsonValue& entry)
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
    return validBaseSite(site) ? std::optional(site) : std::nullopt;
}

QJsonObject baseSiteToJson(const RTKBaseSite& site)
{
    return {{kSiteName, site.name},         {kSiteLatitude, site.latitude}, {kSiteLongitude, site.longitude},
            {kSiteAltitude, site.altitude}, {kSiteAccuracy, site.accuracy}, {kSiteAntennaHeight, site.antennaHeight}};
}

bool addOrReplaceSite(QList<RTKBaseSite>& sites, const RTKBaseSite& site)
{
    if (!validBaseSite(site)) {
        return false;
    }
    const auto existing = std::ranges::find(sites, site.name, &RTKBaseSite::name);
    if (existing != sites.end()) {
        *existing = site;
    } else if (sites.size() < RTKSettings::MaxBaseSites) {
        sites.append(site);
    } else {
        return false;
    }
    return true;
}

}  // namespace

bool RTKBaseSite::matchesPosition(const RTKBaseSite& other) const
{
    // Applying a site rounds only height and accuracy to the precision of their settings Facts.
    return latitude == other.latitude && longitude == other.longitude && static_cast<float>(altitude) == static_cast<float>(other.altitude) &&
        static_cast<float>(accuracy) == static_cast<float>(other.accuracy) && antennaHeight == other.antennaHeight;
}

DECLARE_SETTINGGROUP(RTK, "RTK")
{
    migrateLegacySettings();
    for (Fact* fact : {fixedBasePositionLatitude(), fixedBasePositionLongitude(), fixedBasePositionAltitude(), fixedBasePositionAccuracy(), fixedBaseAntennaHeight()}) {
        (void) connect(fact, &Fact::rawValueChanged, this, &RTKSettings::fixedBasePositionChanged);
    }
    (void) connect(savedBaseSites(), &Fact::rawValueChanged, this, &RTKSettings::_loadBaseSites);
    _loadBaseSites();
}

QStringList RTKSettings::baseSiteNames() const
{
    QStringList names;
    for (const auto& site : _baseSites) {
        names.append(site.name);
    }
    return names;
}

bool RTKSettings::setFixedBasePosition(RTKBaseSite site)
{
    site.name = site.name.trimmed();
    if (site.name.isEmpty()) {
        return validBasePosition(site) && _writeBasePosition(&site, nullptr);
    }
    auto sites = _baseSites;
    return addOrReplaceSite(sites, site) && _writeBasePosition(&site, &sites);
}

bool RTKSettings::saveBaseSite(RTKBaseSite site)
{
    site.name = site.name.trimmed();
    auto sites = _baseSites;
    return addOrReplaceSite(sites, site) && _writeBasePosition(nullptr, &sites);
}

RTKBaseSite RTKSettings::fixedBasePosition()
{
    return {.name = {},
            .latitude = fixedBasePositionLatitude()->rawValue().toDouble(),
            .longitude = fixedBasePositionLongitude()->rawValue().toDouble(),
            .altitude = fixedBasePositionAltitude()->rawValue().toDouble(),
            .accuracy = fixedBasePositionAccuracy()->rawValue().toDouble(),
            .antennaHeight = fixedBaseAntennaHeight()->rawValue().toDouble()};
}

bool RTKSettings::saveFixedBasePositionAsSite(const QString& siteName)
{
    auto site = fixedBasePosition();
    site.name = siteName;
    return saveBaseSite(site);
}

bool RTKSettings::useBaseSite(const QString& siteName)
{
    const auto saved = std::ranges::find(std::as_const(_baseSites), siteName, &RTKBaseSite::name);
    if (saved == _baseSites.cend()) {
        return false;
    }
    return _writeBasePosition(&*saved, nullptr);
}

bool RTKSettings::removeBaseSite(const QString& siteName)
{
    QList<RTKBaseSite> sites = _baseSites;
    if (sites.removeIf([&siteName](const RTKBaseSite& site) { return site.name == siteName; }) == 0) {
        return false;
    }
    return _writeBasePosition(nullptr, &sites);
}

void RTKSettings::_loadBaseSites()
{
    const QString saved = savedBaseSites()->rawValue().toString();
    const QJsonDocument document = QJsonDocument::fromJson(saved.toUtf8());
    const QJsonArray entries = document.array();
    QList<RTKBaseSite> sites;
    for (const auto& entry : entries) {
        const std::optional<RTKBaseSite> site = baseSiteFromJson(entry);
        if (site && sites.size() < MaxBaseSites && std::ranges::find(sites, site->name, &RTKBaseSite::name) == sites.cend()) {
            sites.append(*site);
        }
    }
    // The entries hold the base station's location, so the log only counts them.
    if (!saved.isEmpty() && !document.isArray()) {
        qCWarning(RTKSettingsLog) << "Ignoring saved base sites because the value is not a JSON array";
    } else if (sites.size() != entries.size()) {
        qCWarning(RTKSettingsLog) << "Dropped" << entries.size() - sites.size() << "of" << entries.size() << "saved base sites: not a valid site, a repeated name, or more than"
                                  << static_cast<int>(MaxBaseSites);
    }
    if (sites != _baseSites) {
        _baseSites = std::move(sites);
        emit baseSitesChanged();
    }
}

bool RTKSettings::_writeBasePosition(const RTKBaseSite* position, const QList<RTKBaseSite>* sites)
{
    if (_writingBasePosition) {
        return false;
    }
    const QScopedValueRollback writing(_writingBasePosition, true);
    struct Field
    {
        Fact* fact;
        QVariant value;
        QVariant previous = fact->rawValue();
    };
    QList<Field> fields;
    if (position) {
        fields = {
            {fixedBasePositionLatitude(), position->latitude},
            {fixedBasePositionLongitude(), position->longitude},
            {fixedBasePositionAltitude(), static_cast<float>(position->altitude)},
            {fixedBasePositionAccuracy(), static_cast<float>(position->accuracy)},
            {fixedBaseAntennaHeight(), position->antennaHeight},
        };
    }
    if (sites) {
        QJsonArray entries;
        for (const auto& site : *sites) {
            entries.append(baseSiteToJson(site));
        }
        const QString json = sites->isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact));
        fields.append(Field{savedBaseSites(), json});
    }
    for (const auto& field : std::as_const(fields)) {
        field.fact->setRawValue(field.value);
    }
    // A synchronous observer can change an earlier Fact. Roll back the site and fixed position together.
    if (!std::ranges::all_of(fields, [](const Field& field) { return field.fact->rawValue() == field.value; })) {
        for (const auto& field : std::as_const(fields)) {
            field.fact->setRawValue(field.previous);
        }
        return false;
    }
    return true;
}

DECLARE_SETTINGSFACT(RTKSettings, receiverRole)
DECLARE_SETTINGSFACT(RTKSettings, forwardReceiverRtcm)
DECLARE_SETTINGSFACT(RTKSettings, baseReceiverManufacturers)
DECLARE_SETTINGSFACT(RTKSettings, surveyInAccuracyLimit)
DECLARE_SETTINGSFACT(RTKSettings, surveyInMinObservationDuration)
DECLARE_SETTINGSFACT(RTKSettings, receiverAveragingDuration)
DECLARE_SETTINGSFACT(RTKSettings, connectionType)
DECLARE_SETTINGSFACT(RTKSettings, tcpHost)
DECLARE_SETTINGSFACT(RTKSettings, tcpPort)
DECLARE_SETTINGSFACT(RTKSettings, udpPort)
DECLARE_SETTINGSFACT(RTKSettings, autoConnect)
DECLARE_SETTINGSFACT(RTKSettings, gcsPositionSource)
DECLARE_SETTINGSFACT(RTKSettings, serialDevice)
DECLARE_SETTINGSFACT(RTKSettings, serialBaudRate)
DECLARE_SETTINGSFACT(RTKSettings, useFixedBasePosition)
DECLARE_SETTINGSFACT(RTKSettings, fixedBasePositionFormat)
DECLARE_SETTINGSFACT(RTKSettings, fixedBaseAntennaHeight)
DECLARE_SETTINGSFACT(RTKSettings, fixedBasePositionLatitude)
DECLARE_SETTINGSFACT(RTKSettings, fixedBasePositionLongitude)
DECLARE_SETTINGSFACT(RTKSettings, fixedBasePositionAltitude)
DECLARE_SETTINGSFACT(RTKSettings, fixedBasePositionAccuracy)
DECLARE_SETTINGSFACT(RTKSettings, baseCorrectionConstellations)
DECLARE_SETTINGSFACT(RTKSettings, compactRtcmCorrections)
DECLARE_SETTINGSFACT(RTKSettings, savedBaseSites)
