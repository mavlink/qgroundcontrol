#include "NTRIPSavedCaster.h"

#include <algorithm>

#include "NTRIPConnectionConfig.h"

namespace {

// The keys of a saved caster.
constexpr QLatin1StringView kCasterName("name");
constexpr QLatin1StringView kCasterHost("host");
constexpr QLatin1StringView kCasterPort("port");
constexpr QLatin1StringView kCasterUsername("username");
constexpr QLatin1StringView kCasterPassword("password");
constexpr QLatin1StringView kCasterMountpoint("mountpoint");
constexpr QLatin1StringView kCasterUseTls("useTls");
constexpr QLatin1StringView kCasterAllowSelfSigned("allowSelfSignedCerts");
constexpr QLatin1StringView kCasterPin("pinnedCertificate");

}  // namespace

NTRIPConnectionConfig NTRIPSavedCaster::connection() const
{
    return {.host = host,
            .port = port,
            .username = username,
            .password = password,
            .mountpoint = mountpoint,
            .useTls = useTls,
            .allowSelfSignedCerts = allowSelfSignedCerts,
            .pinnedCertificate = pinnedCertificate};
}

QString NTRIPSavedCaster::endpoint() const
{
    return connection().endpoint();
}

bool NTRIPSavedCaster::valid() const
{
    const auto bounded = [](const QString& text) { return text.size() <= MAX_TEXT_LENGTH; };
    const auto hostCharacter = [](QChar c) { return !c.isSpace() && c.category() != QChar::Other_Control; };
    return std::ranges::none_of(name, [](QChar ch) { return ch.category() == QChar::Other_Control; }) && !name.isEmpty() && name.size() <= MAX_NAME_LENGTH && !host.isEmpty() &&
        bounded(host) && std::ranges::all_of(host, hostCharacter) && port >= 1 && port <= 65535 && bounded(username) && bounded(password) && bounded(mountpoint);
}

NTRIPSavedCaster NTRIPSavedCaster::asStored() const
{
    NTRIPSavedCaster caster = *this;
    caster.name = caster.name.trimmed();
    caster.pinnedCertificate = pinWithLiteralInBrackets(caster.pinnedCertificate);
    if (!caster.allowSelfSignedCerts || !caster.pinnedCertificate.startsWith(caster.connection().endpoint() + QLatin1Char('|'))) {
        caster.pinnedCertificate.clear();
    }
    return caster;
}

std::optional<NTRIPSavedCaster> NTRIPSavedCaster::fromJson(const QJsonObject& object)
{
    const QJsonValue name = object.value(kCasterName);
    const QJsonValue host = object.value(kCasterHost);
    const QJsonValue port = object.value(kCasterPort);
    if (!name.isString() || !host.isString() || !port.isDouble()) {
        return std::nullopt;
    }
    // A port that is not a whole number reads as 0, which is not a port.
    NTRIPSavedCaster caster;
    caster.name = name.toString();
    caster.host = host.toString();
    caster.port = port.toInt();
    // The other keys may be absent, but not of another type.
    const auto text = [&object](QLatin1StringView key, QString& value) {
        const QJsonValue saved = object.value(key);
        value = saved.toString();
        return saved.isString() || saved.isUndefined();
    };
    const auto flag = [&object](QLatin1StringView key, bool& value) {
        const QJsonValue saved = object.value(key);
        value = saved.toBool();
        return saved.isBool() || saved.isUndefined();
    };
    if (!text(kCasterUsername, caster.username) || !text(kCasterPassword, caster.password) || !text(kCasterMountpoint, caster.mountpoint) ||
        !text(kCasterPin, caster.pinnedCertificate) || !flag(kCasterUseTls, caster.useTls) || !flag(kCasterAllowSelfSigned, caster.allowSelfSignedCerts)) {
        return std::nullopt;
    }
    caster = caster.asStored();
    return caster.valid() ? std::optional(caster) : std::nullopt;
}

QJsonObject NTRIPSavedCaster::toJson() const
{
    return {{kCasterName, name},
            {kCasterHost, host},
            {kCasterPort, port},
            {kCasterUsername, username},
            {kCasterPassword, password},
            {kCasterMountpoint, mountpoint},
            {kCasterUseTls, useTls},
            {kCasterAllowSelfSigned, allowSelfSignedCerts},
            {kCasterPin, pinnedCertificate}};
}

QString NTRIPSavedCaster::pinWithLiteralInBrackets(const QString& pin)
{
    // The final colon before the digest separates the port.
    const qsizetype digest = pin.lastIndexOf(QLatin1Char('|'));
    const qsizetype port = digest < 0 ? -1 : pin.lastIndexOf(QLatin1Char(':'), digest);
    if (port < 0) {
        return pin;
    }
    const QString host = pin.first(port);
    if (!host.contains(QLatin1Char(':')) || host.startsWith(QLatin1Char('['))) {
        return pin;
    }
    return QLatin1Char('[') + host + QLatin1Char(']') + pin.sliced(port);
}
