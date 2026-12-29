/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "SettingsGroup.h"

class JoystickSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    JoystickSettings(const QString& joystickName, int axisCount, int buttonCount, QObject* parent = nullptr);

    /// QSettings group holding the settings for the named joystick
    static QString settingsGroupName(const QString& joystickName);

    /// QSettings child group under settingsGroupName() holding per-button action assignments
    static constexpr const char* buttonActionArrayGroup = "JoystickButtonActionSettingsArray";

    DEFINE_SETTINGFACT(calibrated)
    DEFINE_SETTINGFACT(rawJoystick)
    DEFINE_SETTINGFACT(circleCorrection)
    DEFINE_SETTINGFACT(useDeadband)
    DEFINE_SETTINGFACT(negativeThrust)
    DEFINE_SETTINGFACT(throttleSmoothing)
    DEFINE_SETTINGFACT(axisFrequencyHz)
    DEFINE_SETTINGFACT(buttonFrequencyHz)
    DEFINE_SETTINGFACT(throttleModeCenterZero)
    DEFINE_SETTINGFACT(transmitterMode)
    DEFINE_SETTINGFACT(exponentialPct)
    DEFINE_SETTINGFACT(enableManualControlPitchExtension)
    DEFINE_SETTINGFACT(enableManualControlRollExtension)
    DEFINE_SETTINGFACT(additionalAxesFunction)
    DEFINE_SETTINGFACT(enableAdditionalAxis1)
    DEFINE_SETTINGFACT(enableAdditionalAxis2)
    DEFINE_SETTINGFACT(enableAdditionalAxis3)
    DEFINE_SETTINGFACT(enableAdditionalAxis4)
    DEFINE_SETTINGFACT(enableAdditionalAxis5)
    DEFINE_SETTINGFACT(enableAdditionalAxis6)

private:
    QString _joystickName;
    int _axisCount;
    int _buttonCount;
};
