/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "JoystickSettings.h"

JoystickSettings::JoystickSettings(const QString& joystickName, int axisCount, int buttonCount, QObject* parent)
    : SettingsGroup("Joystick", settingsGroupName(joystickName), parent)
    , _joystickName(joystickName)
    , _axisCount(axisCount)
    , _buttonCount(buttonCount)
{}

QString JoystickSettings::settingsGroupName(const QString& joystickName)
{
    return QStringLiteral("JoystickSettingsV2/%1").arg(joystickName);
}

DECLARE_SETTINGSFACT(JoystickSettings, calibrated)
DECLARE_SETTINGSFACT(JoystickSettings, rawJoystick)
DECLARE_SETTINGSFACT(JoystickSettings, circleCorrection)
DECLARE_SETTINGSFACT(JoystickSettings, negativeThrust)
DECLARE_SETTINGSFACT(JoystickSettings, throttleSmoothing)
DECLARE_SETTINGSFACT(JoystickSettings, axisFrequencyHz)
DECLARE_SETTINGSFACT(JoystickSettings, buttonFrequencyHz)
DECLARE_SETTINGSFACT(JoystickSettings, throttleModeCenterZero)
DECLARE_SETTINGSFACT(JoystickSettings, transmitterMode)
DECLARE_SETTINGSFACT(JoystickSettings, exponentialPct)
DECLARE_SETTINGSFACT(JoystickSettings, rollDeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, pitchDeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, yawDeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, throttleDeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, pitchExtensionDeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, rollExtensionDeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxis1DeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxis2DeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxis3DeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxis4DeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxis5DeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxis6DeadbandPct)
DECLARE_SETTINGSFACT(JoystickSettings, enableManualControlPitchExtension)
DECLARE_SETTINGSFACT(JoystickSettings, enableManualControlRollExtension)
DECLARE_SETTINGSFACT(JoystickSettings, additionalAxesFunction)
DECLARE_SETTINGSFACT(JoystickSettings, enableAdditionalAxis1)
DECLARE_SETTINGSFACT(JoystickSettings, enableAdditionalAxis2)
DECLARE_SETTINGSFACT(JoystickSettings, enableAdditionalAxis3)
DECLARE_SETTINGSFACT(JoystickSettings, enableAdditionalAxis4)
DECLARE_SETTINGSFACT(JoystickSettings, enableAdditionalAxis5)
DECLARE_SETTINGSFACT(JoystickSettings, enableAdditionalAxis6)
