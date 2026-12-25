#pragma once

#include <QtCore/QCoreApplication>
#include <QtCore/QString>
#include <QtCore/QUrl>

struct NTRIPConnectionConfig
{
    Q_DECLARE_TR_FUNCTIONS(NTRIPConnectionConfig)

public:
    QString host;
    int port = 2101;
    QString username;
    QString password;
    QString mountpoint;
    bool useTls = false;
    bool allowSelfSignedCerts = false;
    /// "host:port|sha256-hex" of the self-signed certificate trusted on first use; other endpoints ignore it.
    QString pinnedCertificate;

    bool operator==(const NTRIPConnectionConfig&) const = default;
    [[nodiscard]] QString validationError() const;
    [[nodiscard]] QString streamValidationError() const;
    /// Host without IPv6 brackets, retaining the local interface for scoped addresses.
    [[nodiscard]] QString socketHost() const;
    /// Host and port for display and certificate pins, e.g. [fe80::1%2]:2101.
    [[nodiscard]] QString endpoint() const;
    /// A pin must name this endpoint and contain the lowercase SHA-256 digest written by the TLS session.
    [[nodiscard]] bool validCertificatePin(const QString& pin) const;
    /// The caster's HTTP(S) URL, with the mountpoint as its path when @a withMountpoint is set, else "/".
    [[nodiscard]] QUrl url(bool withMountpoint = true) const;
    /// Credentials go to the caster without TLS.
    [[nodiscard]] bool sendsCredentialsInClear() const;
    /// The user-visible warning when credentials go to the caster without TLS; empty otherwise.
    [[nodiscard]] QString credentialsInClearWarning() const;
};
