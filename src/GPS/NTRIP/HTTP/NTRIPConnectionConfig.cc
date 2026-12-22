#include "NTRIPConnectionConfig.h"

#include <algorithm>

#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>

QString NTRIPConnectionConfig::validationError() const
{
    if (host.isEmpty()) {
        return tr("No host address");
    }
    if (port <= 0 || port > 65535) {
        return tr("Invalid port");
    }

    static const QRegularExpression controlChars(QStringLiteral("[\\x00-\\x1f\\x7f]"));
    if (host.contains(controlChars)) {
        return tr("Invalid host (contains control characters)");
    }
    if (host.contains(QLatin1Char(' '))) {
        return tr("Invalid host (contains spaces)");
    }
    if (mountpoint.contains(controlChars)) {
        return tr("Invalid mountpoint name (contains control characters)");
    }
    if (std::ranges::any_of(mountpoint, [](QChar c) { return c.isSpace(); })) {
        return tr("Invalid mountpoint name (contains spaces)");
    }
    // RFC 7617 forbids colons in Basic-auth usernames.
    if (username.contains(QLatin1Char(':'))) {
        return tr("Invalid username (must not contain ':')");
    }

    return QString();
}

QString NTRIPConnectionConfig::streamValidationError() const
{
    if (const QString error = validationError(); !error.isEmpty()) {
        return error;
    }
    if (mountpoint.isEmpty()) {
        return QCoreApplication::translate("NTRIPConnectionConfig", "Select a mountpoint before connecting");
    }
    return {};
}

QString NTRIPConnectionConfig::socketHost() const
{
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')) && host.contains(QLatin1Char(':'))) {
        return host.sliced(1, host.size() - 2);
    }
    return host;
}

QString NTRIPConnectionConfig::endpoint() const
{
    const QString address = socketHost();
    // Concatenate to preserve numeric interface identifiers such as %2.
    return (address.contains(QLatin1Char(':')) ? QLatin1Char('[') + address + QLatin1Char(']') : address) + QLatin1Char(':') + QString::number(port);
}

bool NTRIPConnectionConfig::validCertificatePin(const QString& pin) const
{
    const QString prefix = endpoint() + QLatin1Char('|');
    return pin.size() == prefix.size() + 64 && pin.startsWith(prefix) &&
        std::ranges::all_of(QStringView(pin).last(64), [](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); });
}

QUrl NTRIPConnectionConfig::url(bool withMountpoint) const
{
    QUrl url;
    url.setScheme(useTls ? QStringLiteral("https") : QStringLiteral("http"));
    url.setHost(socketHost());
    url.setPort(port);
    url.setPath(QLatin1Char('/') + (withMountpoint ? mountpoint : QString()));
    return url;
}

bool NTRIPConnectionConfig::sendsCredentialsInClear() const
{
    return !useTls && (!username.isEmpty() || !password.isEmpty());
}

QString NTRIPConnectionConfig::credentialsInClearWarning() const
{
    return sendsCredentialsInClear() ? QCoreApplication::translate("NTRIPConnectionConfig", "Credentials are being sent without TLS encryption.") : QString();
}
