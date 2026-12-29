#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "RTKBaseSite.h"
#include "SavedList.h"
#include "SettingsGroup.h"

class BaseModeDefinition : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    enum class Mode
    {
        BaseSurveyIn = 0,
        BaseFixed = 1,
        BaseReceiverAveraging = 2,
    };
    Q_ENUM(Mode)

private:
    explicit BaseModeDefinition(QObject* parent = nullptr)
        : QObject(parent)
    {}
};

class RTKSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

    // clang-format off
    Q_PROPERTY(QStringList baseSiteNames READ baseSiteNames NOTIFY baseSitesChanged FINAL)
    Q_PROPERTY(QList<RTKBaseSite> baseSites READ baseSites NOTIFY baseSitesChanged FINAL)
    Q_PROPERTY(RTKBaseSite fixedBasePosition READ fixedBasePosition NOTIFY fixedBasePositionChanged FINAL)
    // clang-format on

public:
    RTKSettings(QObject* parent = nullptr);

    /// Persisted values of receiverRole. The storage type keeps any saved value a valid enum value.
    enum ReceiverRole : quint8
    {
        Passive = 1,
        ConfiguredBase = 2,
    };
    Q_ENUM(ReceiverRole)

    /// Persisted values of connectionType. The storage type keeps any saved value a valid enum value.
    enum ConnectionType : quint8
    {
        Serial = 0,
        Tcp = 1,
        Udp = 2,
        Bluetooth = 3,
    };
    Q_ENUM(ConnectionType)

    enum FixedBasePositionFormat : quint8
    {
        Geodetic = 0,
        Ecef = 1,
    };
    Q_ENUM(FixedBasePositionFormat)

    enum BaseSiteLimit : int
    {
        MaxBaseSites = 50,
        MaxBaseSiteNameLength = SavedList::MAX_NAME_LENGTH,
    };
    Q_ENUM(BaseSiteLimit)

    QList<RTKBaseSite> baseSites() const { return _baseSites; }

    QStringList baseSiteNames() const;
    RTKBaseSite fixedBasePosition();

    /// Let the receiver binding watch exactly the Facts that make up a site.
    template <typename Reader>
    RTKBaseSite readFixedBasePosition(Reader&& read)
    {
        return {.name = {},
                .latitude = read(fixedBasePositionLatitude()).toDouble(),
                .longitude = read(fixedBasePositionLongitude()).toDouble(),
                .altitude = read(fixedBasePositionAltitude()).toDouble(),
                .accuracy = read(fixedBasePositionAccuracy()).toDouble(),
                .antennaHeight = read(fixedBaseAntennaHeight()).toDouble()};
    }

    /// Apply the position to the next connection and optionally keep a named copy.
    bool setFixedBasePosition(RTKBaseSite site);
    bool saveBaseSite(RTKBaseSite site);
    Q_INVOKABLE bool saveFixedBasePositionAsSite(const QString& siteName);
    Q_INVOKABLE bool useBaseSite(const QString& siteName);
    Q_INVOKABLE bool removeBaseSite(const QString& siteName);

    DEFINE_SETTING_NAME_GROUP()
    DEFINE_SETTINGFACT(receiverRole)
    DEFINE_SETTINGFACT(forwardReceiverRtcm)
    DEFINE_SETTINGFACT(sendCorrections)
    DEFINE_SETTINGFACT(baseReceiverManufacturers)
    DEFINE_SETTINGFACT(surveyInAccuracyLimit)
    DEFINE_SETTINGFACT(surveyInMinObservationDuration)
    DEFINE_SETTINGFACT(receiverAveragingDuration)
    DEFINE_SETTINGFACT(connectionType)
    DEFINE_SETTINGFACT(tcpHost)
    DEFINE_SETTINGFACT(tcpPort)
    DEFINE_SETTINGFACT(udpPort)
    DEFINE_SETTINGFACT(autoConnect)
    DEFINE_SETTINGFACT(gcsPositionSource)
    DEFINE_SETTINGFACT(gcsHeadingOffset)
    DEFINE_SETTINGFACT(bluetoothAddress)
    DEFINE_SETTINGFACT(bluetoothName)
    DEFINE_SETTINGFACT(serialDevice)
    DEFINE_SETTINGFACT(serialBaudRate)
    DEFINE_SETTINGFACT(useFixedBasePosition)
    DEFINE_SETTINGFACT(fixedBasePositionFormat)
    DEFINE_SETTINGFACT(fixedBaseAntennaHeight)
    DEFINE_SETTINGFACT(fixedBasePositionLatitude)
    DEFINE_SETTINGFACT(fixedBasePositionLongitude)
    DEFINE_SETTINGFACT(fixedBasePositionAltitude)
    DEFINE_SETTINGFACT(fixedBasePositionAccuracy)
    DEFINE_SETTINGFACT(baseCorrectionConstellations)
    DEFINE_SETTINGFACT(compactRtcmCorrections)
    DEFINE_SETTINGFACT(savedBaseSites)

signals:
    void baseSitesChanged();
    void fixedBasePositionChanged();

private:
    void _loadBaseSites();
    bool _writeBasePosition(const RTKBaseSite* position, const QList<RTKBaseSite>* sites);

    QList<RTKBaseSite> _baseSites;
    bool _writingBasePosition = false;
};
