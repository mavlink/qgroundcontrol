#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "SettingsGroup.h"

/// Connection settings for the passive ground station receiver. The connection type uses RTKSettings::ConnectionType.
class PositionReceiverSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    explicit PositionReceiverSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()

    /// Select this receiver for positioning even while it is disconnected.
    DEFINE_SETTINGFACT(enabled)
    DEFINE_SETTINGFACT(connectionType)
    DEFINE_SETTINGFACT(tcpHost)
    DEFINE_SETTINGFACT(tcpPort)
    DEFINE_SETTINGFACT(udpPort)
    DEFINE_SETTINGFACT(bluetoothAddress)
    DEFINE_SETTINGFACT(bluetoothName)
    DEFINE_SETTINGFACT(serialDevice)
    DEFINE_SETTINGFACT(serialBaudRate)
    DEFINE_SETTINGFACT(sendCorrections)
};
