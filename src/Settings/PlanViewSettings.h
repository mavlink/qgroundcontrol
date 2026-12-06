#pragma once

#include <QtQmlIntegration/QtQmlIntegration>

#include "SettingsGroup.h"

class PlanViewSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
public:
    PlanViewSettings(QObject* parent = nullptr);
    DEFINE_SETTING_NAME_GROUP()

    // Most individual settings related to PlanView are still in AppSettings due to historical reasons.

    DEFINE_SETTINGFACT(displayPresetsTabFirst)
    DEFINE_SETTINGFACT(showMissionItemStatus)
    DEFINE_SETTINGFACT(useConditionGate)
    DEFINE_SETTINGFACT(takeoffItemNotRequired)
    DEFINE_SETTINGFACT(allowMultipleLandingPatterns)
    DEFINE_SETTINGFACT(showGimbalOnlyWhenSet)
    DEFINE_SETTINGFACT(vtolTransitionDistance)
    DEFINE_SETTINGFACT(useGeoMapEngine)
    DEFINE_SETTINGFACT(geoMapCameraMode)
    DEFINE_SETTINGFACT(geoMapCameraTilt)
};
