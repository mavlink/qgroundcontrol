#pragma once

#include <optional>

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtQmlIntegration/QtQmlIntegration>

struct NTRIPConnectionConfig;

/// A caster connection saved under a name, which the NTRIP connection settings can be filled from.
struct NTRIPSavedCaster
{
    Q_GADGET
    QML_VALUE_TYPE(ntripSavedCaster)

    // clang-format off
    Q_PROPERTY(QString name       MEMBER name       FINAL)
    Q_PROPERTY(QString host       MEMBER host       FINAL)
    Q_PROPERTY(int     port       MEMBER port       FINAL)
    Q_PROPERTY(QString mountpoint MEMBER mountpoint FINAL)
    Q_PROPERTY(QString endpoint   READ   endpoint   FINAL)
    Q_PROPERTY(bool    useTls     MEMBER useTls     FINAL)
    // clang-format on

public:
    static constexpr int MAX_NAME_LENGTH = 64;
    /// Of the host, the user name, the password and the mountpoint.
    static constexpr int MAX_TEXT_LENGTH = 255;

    QString name;
    QString host;
    int port = 2101;
    QString username;
    /// Stored as ntripPassword is, in the settings. QML does not read it.
    QString password;
    QString mountpoint;
    bool useTls = false;
    bool allowSelfSignedCerts = false;
    /// The self-signed certificate trusted for this caster when it was saved, as ntripPinnedCertificate holds it;
    /// empty when none was.
    QString pinnedCertificate;

    [[nodiscard]] NTRIPConnectionConfig connection() const;
    [[nodiscard]] QString endpoint() const;

    /// Whether the caster can be saved. The pin is not checked.
    [[nodiscard]] bool valid() const;
    /// The caster as it is saved: its name without surrounding spaces, and its pin only when it accepts self-signed
    /// certificates and the pin is its own.
    [[nodiscard]] NTRIPSavedCaster asStored() const;

    /// The caster a saved entry holds; empty for an entry that is not a valid caster.
    [[nodiscard]] static std::optional<NTRIPSavedCaster> fromJson(const QJsonObject& object);
    /// Holds the password.
    [[nodiscard]] QJsonObject toJson() const;

    /// Older settings wrote IPv6 addresses in a pin without brackets.
    [[nodiscard]] static QString pinWithLiteralInBrackets(const QString& pin);

    bool operator==(const NTRIPSavedCaster&) const = default;
};
