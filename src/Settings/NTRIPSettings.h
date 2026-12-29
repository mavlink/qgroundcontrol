#pragma once

#include <QtCore/QList>
#include <QtCore/QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include "NTRIPSavedCaster.h"
#include "SavedList.h"
#include "SettingsGroup.h"

class NTRIPSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

    // clang-format off
    Q_PROPERTY(QList<NTRIPSavedCaster> savedCasters READ savedCasters NOTIFY savedCastersChanged FINAL)
    // clang-format on

public:
    explicit NTRIPSettings(QObject* parent = nullptr);

    /// Limits of the saved casters, as an enum so that QML reads them from the type.
    enum SavedCasterLimit : int
    {
        MaxSavedCasters = 20,
        MaxSavedCasterNameLength = SavedList::MAX_NAME_LENGTH,
        MaxSavedCasterTextLength = NTRIPSavedCaster::MAX_TEXT_LENGTH,
    };
    Q_ENUM(SavedCasterLimit)

    QList<NTRIPSavedCaster> savedCasters() const { return _savedCasters; }

    /// Read through the binding's Fact reader so all connection fields are watched as well as saved.
    template <typename Reader>
    NTRIPSavedCaster readCaster(const QString& casterName, Reader&& read)
    {
        return {.name = casterName,
                .host = read(ntripServerHostAddress()).toString(),
                .port = read(ntripServerPort()).toInt(),
                .username = read(ntripUsername()).toString(),
                .password = read(ntripPassword()).toString(),
                .mountpoint = read(ntripMountpoint()).toString(),
                .useTls = read(ntripUseTls()).toBool(),
                .allowSelfSignedCerts = read(ntripAllowSelfSignedCerts()).toBool(),
                .pinnedCertificate = read(ntripPinnedCertificate()).toString()};
    }

    /// Saves @a caster under its name without surrounding spaces, replacing the caster of that name. Returns false,
    /// saving nothing, for a name that is empty or longer than MaxSavedCasterNameLength, a caster without a host or
    /// with a host that holds a space or a control character, a port outside 1 to 65535, a text longer than
    /// MaxSavedCasterTextLength, a malformed pin for the caster, or a new name when MaxSavedCasters casters are
    /// saved. A pin for another host or port is not kept.
    bool saveCaster(const NTRIPSavedCaster& caster);
    /// Saves the caster of the connection settings under @a casterName, as saveCaster() does, with the trusted
    /// certificate when that is this caster's.
    Q_INVOKABLE bool saveConnectionAsCaster(const QString& casterName);
    /// Makes the caster saved under @a casterName the caster of the connection settings. Returns false, changing
    /// nothing, when the name is unknown, the selected pin is malformed or the connection is turned on.
    ///
    /// The trusted certificate setting belongs to one host and port. It is kept when it is this caster's, and
    /// otherwise replaced by the one saved with the caster, or cleared: the certificate of the caster used before
    /// never goes on to another.
    Q_INVOKABLE bool useSavedCaster(const QString& casterName);
    /// Moves a named profile to a zero-based position in the failover order.
    Q_INVOKABLE bool moveSavedCaster(const QString& casterName, int destination);
    /// Returns false when no caster has that name.
    Q_INVOKABLE bool removeSavedCaster(const QString& casterName);

    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(ntripServerConnectEnabled)
    DEFINE_SETTINGFACT(ntripServerHostAddress)
    DEFINE_SETTINGFACT(ntripServerPort)
    DEFINE_SETTINGFACT(ntripUsername)
    DEFINE_SETTINGFACT(ntripPassword)
    DEFINE_SETTINGFACT(ntripMountpoint)
    DEFINE_SETTINGFACT(ntripWhitelist)
    DEFINE_SETTINGFACT(ntripUseTls)
    DEFINE_SETTINGFACT(ntripAllowSelfSignedCerts)
    /// Not shown in the UI: host:port and SHA-256 digest of the self-signed caster certificate trusted on first
    /// connection, cleared when self-signed certificates are no longer accepted.
    DEFINE_SETTINGFACT(ntripPinnedCertificate)
    DEFINE_SETTINGFACT(ntripGgaPositionSource)
    DEFINE_SETTINGFACT(ntripGgaIntervalSec)
    /// Not shown in the UI: the saved casters as JSON, each with its password.
    DEFINE_SETTINGFACT(ntripSavedCasters)
    DEFINE_SETTINGFACT(ntripFailoverEnabled)
    DEFINE_SETTINGFACT(ntripRequireVehicle)

signals:
    void savedCastersChanged();

private:
    /// Reads the casters from ntripSavedCasters, dropping the entries that are not valid.
    void _loadSavedCasters();
    void _bracketPinnedLiteral();
    void _storeSavedCasters(const QList<NTRIPSavedCaster>& casters);

    QList<NTRIPSavedCaster> _savedCasters;
};
