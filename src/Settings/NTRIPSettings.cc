#include "NTRIPSettings.h"

#include <algorithm>
#include <optional>
#include <utility>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>

#include "NTRIPConnectionConfig.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(NTRIPSettingsLog, "GPS.Settings.NTRIPSettings")

DECLARE_SETTINGGROUP(NTRIP, "NTRIP")
{
    (void) connect(ntripSavedCasters(), &Fact::rawValueChanged, this, &NTRIPSettings::_loadSavedCasters);
    _loadSavedCasters();
    (void) connect(ntripPinnedCertificate(), &Fact::rawValueChanged, this, &NTRIPSettings::_bracketPinnedLiteral);
    _bracketPinnedLiteral();
}

bool NTRIPSettings::saveCaster(const NTRIPSavedCaster& caster)
{
    const NTRIPSavedCaster saved = caster.asStored();
    if (!saved.valid() || (!saved.pinnedCertificate.isEmpty() && !saved.connection().validCertificatePin(saved.pinnedCertificate))) {
        return false;
    }
    QList<NTRIPSavedCaster> casters = _savedCasters;
    const auto existing = std::ranges::find(casters, saved.name, &NTRIPSavedCaster::name);
    if (existing != casters.end()) {
        *existing = saved;
    } else if (casters.size() < MaxSavedCasters) {
        casters.append(saved);
    } else {
        return false;
    }
    _storeSavedCasters(casters);
    return true;
}

bool NTRIPSettings::saveConnectionAsCaster(const QString& casterName)
{
    return saveCaster(readCaster(casterName, [](Fact* fact) { return fact->rawValue(); }));
}

bool NTRIPSettings::useSavedCaster(const QString& casterName)
{
    // Keep a snapshot because a connection Fact observer can remove the selected caster.
    const auto casters = savedCasters();
    const auto saved = std::ranges::find(casters, casterName, &NTRIPSavedCaster::name);
    if (saved == casters.cend() || ntripServerConnectEnabled()->rawValue().toBool()) {
        return false;
    }
    const NTRIPSavedCaster& caster = *saved;
    QString pin;
    if (caster.allowSelfSignedCerts) {
        const QString trusted = ntripPinnedCertificate()->rawValue().toString();
        const auto connection = caster.connection();
        pin = trusted.startsWith(connection.endpoint() + QLatin1Char('|')) ? trusted : caster.pinnedCertificate;
        if (!pin.isEmpty() && !connection.validCertificatePin(pin)) {
            // Do not silently replace a damaged trust record with a first-use connection.
            return false;
        }
    }
    // The caster and whether its certificate may be self-signed come before the pin, so that no reader of the
    // settings sees the pin beside a caster or a choice it does not belong to.
    ntripServerHostAddress()->setRawValue(caster.host);
    ntripServerPort()->setRawValue(caster.port);
    ntripUseTls()->setRawValue(caster.useTls);
    ntripAllowSelfSignedCerts()->setRawValue(caster.allowSelfSignedCerts);
    ntripUsername()->setRawValue(caster.username);
    ntripPassword()->setRawValue(caster.password);
    ntripMountpoint()->setRawValue(caster.mountpoint);
    ntripPinnedCertificate()->setRawValue(pin);
    return true;
}

bool NTRIPSettings::moveSavedCaster(const QString& casterName, int destination)
{
    if (destination < 0 || destination >= _savedCasters.size()) {
        return false;
    }
    const auto found = std::ranges::find(std::as_const(_savedCasters), casterName, &NTRIPSavedCaster::name);
    if (found == _savedCasters.cend()) {
        return false;
    }
    const qsizetype source = std::distance(_savedCasters.cbegin(), found);
    if (source != destination) {
        QList<NTRIPSavedCaster> casters = _savedCasters;
        casters.move(source, destination);
        _storeSavedCasters(casters);
    }
    return true;
}

bool NTRIPSettings::removeSavedCaster(const QString& casterName)
{
    QList<NTRIPSavedCaster> casters = _savedCasters;
    if (casters.removeIf([&casterName](const NTRIPSavedCaster& caster) { return caster.name == casterName; }) == 0) {
        return false;
    }
    _storeSavedCasters(casters);
    return true;
}

void NTRIPSettings::_bracketPinnedLiteral()
{
    const QString pin = ntripPinnedCertificate()->rawValue().toString();
    if (const QString current = NTRIPSavedCaster::pinWithLiteralInBrackets(pin); current != pin) {
        ntripPinnedCertificate()->setRawValue(current);
    }
}

void NTRIPSettings::_loadSavedCasters()
{
    const QString saved = ntripSavedCasters()->rawValue().toString();
    const QJsonDocument document = QJsonDocument::fromJson(saved.toUtf8());
    const QJsonArray entries = document.array();
    QList<NTRIPSavedCaster> casters;
    for (const auto& entry : entries) {
        const std::optional<NTRIPSavedCaster> caster = NTRIPSavedCaster::fromJson(entry.toObject());
        if (caster && casters.size() < MaxSavedCasters && std::ranges::find(casters, caster->name, &NTRIPSavedCaster::name) == casters.cend()) {
            casters.append(*caster);
        }
    }
    // The entries hold passwords, so the log only counts them.
    if (!saved.isEmpty() && !document.isArray()) {
        qCWarning(NTRIPSettingsLog) << "The saved casters are not a JSON array; none are used";
    } else if (casters.size() != entries.size()) {
        qCWarning(NTRIPSettingsLog) << "Dropped" << entries.size() - casters.size() << "of" << entries.size() << "saved casters: not a valid caster, a repeated name, or more than"
                                    << static_cast<int>(MaxSavedCasters);
    }
    if (casters != _savedCasters) {
        _savedCasters = std::move(casters);
        emit savedCastersChanged();
    }
}

void NTRIPSettings::_storeSavedCasters(const QList<NTRIPSavedCaster>& casters)
{
    QJsonArray entries;
    for (const NTRIPSavedCaster& caster : casters) {
        entries.append(caster.toJson());
    }
    // The Fact's change loads the casters back.
    ntripSavedCasters()->setRawValue(casters.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact)));
}

DECLARE_SETTINGSFACT(NTRIPSettings, ntripServerConnectEnabled)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripServerHostAddress)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripServerPort)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripUsername)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripPassword)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripMountpoint)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripWhitelist)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripUseTls)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripAllowSelfSignedCerts)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripPinnedCertificate)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripGgaPositionSource)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripGgaIntervalSec)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripSavedCasters)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripFailoverEnabled)
DECLARE_SETTINGSFACT(NTRIPSettings, ntripRequireVehicle)
